#include "appimage.h"
#include "bridge.h"

#include <KConfigGroup>
#include <KDesktopFile>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>

#include <unistd.h>

namespace
{
#if defined(__x86_64__)
constexpr quint16 hostMachine = 62;
#elif defined(__aarch64__)
constexpr quint16 hostMachine = 183;
#else
constexpr quint16 hostMachine = 0;
#endif

QString home()
{
    return QDir::homePath();
}

QString launchersFolder()
{
    return home() + QStringLiteral("/.local/share/applications");
}

QString iconsFolder()
{
    return home() + QStringLiteral("/.local/share/icons/hicolor");
}

QString launcherPath(const QString &id)
{
    return launchersFolder() + QStringLiteral("/appimage-") + id + QStringLiteral(".desktop");
}

QString canonical(const QString &path)
{
    return path.isEmpty() ? QString() : QFileInfo(path).canonicalFilePath();
}

quint64 number(const QByteArray &bytes, qsizetype at, int size, bool little)
{
    quint64 value = 0;
    for (int i = 0; i < size; ++i) {
        value = (value << 8) | quint8(bytes.at(at + (little ? size - 1 - i : i)));
    }
    return value;
}

// Where the squashfs starts in a type 2 AppImage: right after the runtime,
// an ELF program whose section headers come last. -1 when there is none.
qint64 squashfsOffset(QFile &file, const QByteArray &head)
{
    if (head.size() < 64 || !head.startsWith("\x7f" "ELF")) {
        return -1;
    }
    const bool wide = head.at(4) == 2;
    const bool little = head.at(5) == 1;
    const quint64 tableAt = wide ? number(head, 0x28, 8, little) : number(head, 0x20, 4, little);
    const quint64 entrySize = number(head, wide ? 0x3A : 0x2E, 2, little);
    const quint64 entries = number(head, wide ? 0x3C : 0x30, 2, little);
    const quint64 offset = tableAt + entrySize * entries;
    if (offset == 0 || offset >= quint64(file.size()) || !file.seek(qint64(offset)) || file.read(4) != "hsqs") {
        return -1;
    }
    return qint64(offset);
}

// "LocalSend-1.14.0-linux-x86-64.AppImage" is LocalSend, version 1.14.0.
void nameFromFile(const QString &fileName, QString *name, QString *version)
{
    QString base = fileName;
    base.remove(QRegularExpression(QStringLiteral("\\.appimage$"), QRegularExpression::CaseInsensitiveOption));
    base.remove(QRegularExpression(QStringLiteral("[-_. ]?(x86[-_]64|amd64|aarch64|arm64|armhf|i[3-6]86|x64)\\b.*$"), QRegularExpression::CaseInsensitiveOption));
    const QStringList words = base.split(QRegularExpression(QStringLiteral("[-_ ]+")), Qt::SkipEmptyParts);
    static const QRegularExpression versionWord(QStringLiteral("^v?(\\d+(\\.\\d+)*[\\w.+~]*)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression noise(QStringLiteral("^(linux|appimage|setup|portable|release|latest)$"), QRegularExpression::CaseInsensitiveOption);
    QStringList kept;
    for (const QString &word : words) {
        const auto match = versionWord.match(word);
        if (match.hasMatch()) {
            if (version->isEmpty()) {
                *version = match.captured(1);
            }
            if (!kept.isEmpty()) {
                break;
            }
            continue;
        }
        if (noise.match(word).hasMatch()) {
            if (!kept.isEmpty()) {
                break;
            }
            continue;
        }
        kept << word;
    }
    *name = kept.isEmpty() ? QFileInfo(fileName).completeBaseName() : kept.join(QLatin1Char(' '));
}

QString makeId(const QString &text)
{
    QString id = text;
    id.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("-"));
    id.remove(QRegularExpression(QStringLiteral("^[-.]+|-+$")));
    return id.left(80);
}

// Takes paths out of the AppImage into dir. Paths that are not in it are
// left out without complaint.
void extract(const AppImageInfo &info, qint64 offset, const QString &dir, const QStringList &paths)
{
    if (paths.isEmpty()) {
        return;
    }
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    if (info.type == 1) {
        process.start(QStringLiteral("bsdtar"), QStringList{QStringLiteral("-xf"), info.path, QStringLiteral("-C"), dir} + paths);
    } else {
        process.start(QStringLiteral("unsquashfs"), QStringList{QStringLiteral("-o"), QString::number(offset), QStringLiteral("-d"), dir, QStringLiteral("-f"),
                                                                 QStringLiteral("-n"), QStringLiteral("-q"), QStringLiteral("-no-xattrs"), info.path}
                          + paths);
    }
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(2000);
    }
}

// Follows links inside the AppImage (its launcher and icon at the top are
// usually links into usr/share), taking each target out in turn. Returns
// the real file's path inside dir, or nothing.
QString materialize(const AppImageInfo &info, qint64 offset, const QString &dir, QString relative)
{
    for (int hop = 0; hop < 8; ++hop) {
        const QFileInfo file(dir + QLatin1Char('/') + relative);
        if (!file.isSymLink()) {
            return file.isFile() ? file.absoluteFilePath() : QString();
        }
        // Read as written: Qt would resolve it against this PC's folders.
        QByteArray buffer(4096, Qt::Uninitialized);
        const ssize_t size = ::readlink(QFile::encodeName(file.absoluteFilePath()).constData(), buffer.data(), buffer.size() - 1);
        if (size <= 0) {
            return {};
        }
        const QString link = QFile::decodeName(buffer.left(size));
        QString next;
        // An absolute link points inside the AppImage, not at this PC.
        if (link.startsWith(QLatin1Char('/'))) {
            next = QDir::cleanPath(link.mid(1));
        } else {
            const QString parent = QFileInfo(relative).path();
            next = QDir::cleanPath((parent == QLatin1String(".") ? QString() : parent + QLatin1Char('/')) + link);
        }
        if (next.isEmpty() || next == QLatin1String("..") || next.startsWith(QLatin1String("../")) || next.startsWith(QLatin1Char('/'))) {
            return {};
        }
        QFile::remove(file.absoluteFilePath());
        extract(info, offset, dir, {next});
        relative = next;
    }
    return {};
}

// The biggest picture among the candidates, a drawing first.
QString bestIcon(const QStringList &files)
{
    QString best;
    int bestSide = -1;
    for (const QString &file : files) {
        if (file.isEmpty()) {
            continue;
        }
        QFile probe(file);
        if (!probe.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray head = probe.read(1024);
        if (head.contains("<svg")) {
            return file;
        }
        const QSize size = QImageReader(file).size();
        const int side = qMax(size.width(), size.height());
        if (side > bestSide) {
            bestSide = side;
            best = file;
        }
    }
    return best;
}

// Quoted for a launcher's Exec line, as the desktop entry rules ask.
QString execArgument(QString text)
{
    text.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    text.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    text.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    text.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    text.replace(QLatin1Char('%'), QStringLiteral("%%"));
    QString quoted = QLatin1Char('"') + text + QLatin1Char('"');
    quoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    return quoted;
}

QString entryValue(QString text)
{
    text.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    text.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    return text;
}

void removeIcons(const QString &id)
{
    QDirIterator it(iconsFolder(), {QStringLiteral("appimage-") + id + QStringLiteral(".*")}, QDir::Files | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile::remove(it.next());
    }
}

// Puts the app's icon among the home folder's icons. Pictures that are not
// square or not a usual size are fitted into a square.
QString installIcon(const QString &file, const QString &id)
{
    if (file.isEmpty()) {
        return {};
    }
    QFile probe(file);
    if (!probe.open(QIODevice::ReadOnly)) {
        return {};
    }
    const bool svg = probe.read(1024).contains("<svg");
    probe.close();
    const QString name = QStringLiteral("appimage-") + id;
    if (svg) {
        const QString folder = iconsFolder() + QStringLiteral("/scalable/apps");
        const QString target = folder + QLatin1Char('/') + name + QStringLiteral(".svg");
        QDir().mkpath(folder);
        QFile::remove(target);
        return QFile::copy(file, target) ? target : QString();
    }
    QImage image = QImageReader(file).read();
    if (image.isNull()) {
        return {};
    }
    static const QList<int> sizes = {16, 22, 24, 32, 48, 64, 96, 128, 256, 512};
    int side = qMax(image.width(), image.height());
    if (image.width() != image.height() || !sizes.contains(side)) {
        side = 16;
        for (int size : sizes) {
            if (size <= 256 && size <= qMax(image.width(), image.height())) {
                side = size;
            }
        }
        const QImage scaled = image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QImage square(side, side, QImage::Format_ARGB32_Premultiplied);
        square.fill(Qt::transparent);
        QPainter painter(&square);
        painter.drawImage((side - scaled.width()) / 2, (side - scaled.height()) / 2, scaled);
        painter.end();
        image = square;
    }
    const QString folder = iconsFolder() + QStringLiteral("/%1x%1/apps").arg(side);
    const QString target = folder + QLatin1Char('/') + name + QStringLiteral(".png");
    QDir().mkpath(folder);
    return image.save(target, "PNG") ? target : QString();
}

QString safeFileName(const QString &name)
{
    QString safe = name;
    safe.replace(QRegularExpression(QStringLiteral("[/\\x00-\\x1f]")), QStringLiteral(" "));
    safe = safe.simplified();
    while (safe.startsWith(QLatin1Char('.'))) {
        safe.remove(0, 1);
    }
    return safe.left(100);
}
}

QJsonObject AppImageInfo::toJson() const
{
    return {
        {QStringLiteral("path"), path},
        {QStringLiteral("type"), type},
        {QStringLiteral("elf"), elf},
        {QStringLiteral("machine"), machine},
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("plainName"), plainName},
        {QStringLiteral("version"), version},
        {QStringLiteral("exec"), exec},
        {QStringLiteral("icon"), iconFile},
        {QStringLiteral("entry"), QJsonArray::fromStringList(entryLines)},
    };
}

namespace AppImageFiles
{
QString applicationsFolder()
{
    return home() + QStringLiteral("/Applications");
}

AppImageInfo read(const QString &path, const QString &dir)
{
    AppImageInfo info;
    info.path = QFileInfo(path).absoluteFilePath();
    QFile file(info.path);
    QByteArray head;
    if (file.open(QIODevice::ReadOnly)) {
        head = file.read(64);
    }
    info.elf = head.startsWith("\x7f" "ELF");
    if (info.elf && head.size() >= 20) {
        const quint16 a = quint8(head.at(18));
        const quint16 b = quint8(head.at(19));
        info.machine = head.at(5) == 1 ? quint16(a | (b << 8)) : quint16(b | (a << 8));
    }
    if (head.size() >= 11 && head.at(8) == 'A' && head.at(9) == 'I' && (head.at(10) == 1 || head.at(10) == 2)) {
        info.type = head.at(10);
    }
    qint64 offset = -1;
    if (info.type != 1 && info.elf) {
        offset = squashfsOffset(file, head);
        if (offset > 0 && info.type == 0 && info.path.endsWith(QLatin1String(".appimage"), Qt::CaseInsensitive)) {
            info.type = 2;
        }
    }
    if (info.type == 0 && info.elf && info.path.endsWith(QLatin1String(".appimage"), Qt::CaseInsensitive) && file.seek(0x8001) && file.read(5) == "CD001") {
        info.type = 1;
    }
    file.close();

    QString fileVersion;
    nameFromFile(QFileInfo(info.path).fileName(), &info.name, &fileVersion);

    const bool readable = (info.type == 1 && !QStandardPaths::findExecutable(QStringLiteral("bsdtar")).isEmpty())
        || (info.type == 2 && offset > 0 && !QStandardPaths::findExecutable(QStringLiteral("unsquashfs")).isEmpty());
    QString entry;
    if (readable) {
        extract(info, offset, dir, {QStringLiteral("*.desktop"), QStringLiteral(".DirIcon")});
        const auto launchers = QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files | QDir::System | QDir::Hidden, QDir::Name);
        for (const QString &launcher : launchers) {
            entry = materialize(info, offset, dir, launcher);
            if (!entry.isEmpty()) {
                info.id = makeId(launcher.chopped(8));
                break;
            }
        }
    }

    QString iconName;
    if (!entry.isEmpty()) {
        KDesktopFile desktop(entry);
        const KConfigGroup group = desktop.desktopGroup();
        if (!desktop.readName().trimmed().isEmpty()) {
            info.name = desktop.readName().trimmed();
        }
        info.version = group.readEntry("X-AppImage-Version").trimmed();
        info.exec = group.readEntry("Exec");
        iconName = desktop.readIcon();
        QFile raw(entry);
        if (raw.open(QIODevice::ReadOnly | QIODevice::Text)) {
            bool inEntry = false;
            while (!raw.atEnd()) {
                const QString line = QString::fromUtf8(raw.readLine()).trimmed();
                if (line.startsWith(QLatin1Char('['))) {
                    inEntry = line == QLatin1String("[Desktop Entry]");
                } else if (inEntry && line.contains(QLatin1Char('=')) && !line.startsWith(QLatin1Char('#'))) {
                    info.entryLines << line;
                    if (line.section(QLatin1Char('='), 0, 0).trimmed() == QLatin1String("Name")) {
                        info.plainName = line.section(QLatin1Char('='), 1).trimmed();
                    }
                }
            }
        }
    }
    if (info.version.isEmpty()) {
        info.version = fileVersion;
    }
    if (info.id.isEmpty()) {
        info.id = makeId(info.name.toLower());
    }
    if (info.id.isEmpty()) {
        info.id = QStringLiteral("app");
    }

    if (readable) {
        QStringList wanted = {QStringLiteral(".DirIcon")};
        if (!iconName.isEmpty() && !iconName.contains(QLatin1Char('/')) && !iconName.contains(QLatin1Char('*'))) {
            for (const QString &kind : {QStringLiteral(".svg"), QStringLiteral(".png"), QStringLiteral(".xpm")}) {
                wanted << iconName + kind;
            }
            wanted << QStringLiteral("usr/share/icons/hicolor/scalable/apps/") + iconName + QStringLiteral(".svg")
                   << QStringLiteral("usr/share/icons/hicolor/256x256/apps/") + iconName + QStringLiteral(".png")
                   << QStringLiteral("usr/share/icons/hicolor/512x512/apps/") + iconName + QStringLiteral(".png");
        }
        extract(info, offset, dir, wanted);
        QStringList found;
        for (const QString &candidate : std::as_const(wanted)) {
            found << materialize(info, offset, dir, candidate);
        }
        info.iconFile = bestIcon(found);
    }
    return info;
}

bool canRunHere(const AppImageInfo &info)
{
    return info.elf && (info.machine == 0 || hostMachine == 0 || info.machine == hostMachine);
}

bool fuseWorks()
{
    if (!QFileInfo::exists(QStringLiteral("/dev/fuse"))) {
        return false;
    }
    if (QStandardPaths::findExecutable(QStringLiteral("fusermount")).isEmpty() && QStandardPaths::findExecutable(QStringLiteral("fusermount3")).isEmpty()) {
        return false;
    }
    for (const char *folder : {"/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/lib/x86_64-linux-gnu", "/usr/lib64", "/usr/lib"}) {
        if (QFileInfo::exists(QString::fromLatin1(folder) + QStringLiteral("/libfuse.so.2"))) {
            return true;
        }
    }
    return false;
}

bool isInstalledCopy(const QString &path)
{
    const QString file = canonical(path);
    if (file.isEmpty()) {
        return false;
    }
    const auto launchers = QDir(launchersFolder()).entryInfoList({QStringLiteral("appimage-*.desktop")}, QDir::Files);
    for (const QFileInfo &launcher : launchers) {
        const KDesktopFile desktop(launcher.absoluteFilePath());
        if (canonical(desktop.desktopGroup().readEntry("X-WildOS-AppImage-File")) == file) {
            return true;
        }
    }
    return false;
}

void run(const QString &program)
{
    QProcess process;
    process.setProgram(program);
    process.setWorkingDirectory(QDir::homePath());
    if (!fuseWorks()) {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("APPIMAGE_EXTRACT_AND_RUN"), QStringLiteral("1"));
        process.setProcessEnvironment(environment);
    }
    process.startDetached();
}

Installed installed(const QString &id)
{
    Installed found;
    const QString launcher = launcherPath(id);
    if (!QFileInfo::exists(launcher)) {
        return found;
    }
    const KDesktopFile desktop(launcher);
    const KConfigGroup group = desktop.desktopGroup();
    found.launcher = launcher;
    found.file = group.readEntry("X-WildOS-AppImage-File");
    found.version = group.readEntry("X-AppImage-Version");
    return found;
}

QString install(const AppImageInfo &info, const std::function<void(int)> &progress, QString *installedFile)
{
    const QString folder = applicationsFolder();
    if (!QDir().mkpath(folder)) {
        return QCoreApplication::translate("AppImageSetup", "The Applications folder in your Home folder couldn't be made.");
    }
    const Installed before = installed(info.id);
    const QString source = canonical(info.path);
    const QString previous = canonical(before.file);

    // The app's own name, unless another app already has a file by that
    // name there.
    QString base = safeFileName(info.plainName.isEmpty() ? info.name : info.plainName);
    if (base.isEmpty()) {
        base = info.id;
    }
    QString target = folder + QLatin1Char('/') + base + QStringLiteral(".AppImage");
    const auto taken = [&](const QString &path) {
        const QString existing = canonical(path);
        return !existing.isEmpty() && existing != previous && existing != source;
    };
    if (taken(target)) {
        target = folder + QLatin1Char('/') + base + QStringLiteral(" (") + info.id + QStringLiteral(").AppImage");
        for (int n = 2; taken(target) && n < 100; ++n) {
            target = folder + QLatin1Char('/') + base + QStringLiteral(" (%1 %2).AppImage").arg(info.id).arg(n);
        }
    }

    if (canonical(target) != source) {
        QFile in(info.path);
        if (!in.open(QIODevice::ReadOnly)) {
            return QCoreApplication::translate("AppImageSetup", "The file can't be read. It may have been moved, or the drive taken out.");
        }
        const qint64 total = in.size();
        if (QStorageInfo(folder).bytesAvailable() < total + 16 * 1024 * 1024) {
            return QCoreApplication::translate("AppImageSetup", "There isn't enough free space. It needs %1 MB.").arg((total + 1024 * 1024 - 1) / (1024 * 1024));
        }
        // Written beside it and swapped in at the end, so a copy of the old
        // version that is open keeps running and nothing is left half done.
        QSaveFile out(target);
        if (!out.open(QIODevice::WriteOnly)) {
            return QCoreApplication::translate("AppImageSetup", "Loomra OS couldn't write to the Applications folder in your Home folder.");
        }
        qint64 done = 0;
        int shown = -1;
        QByteArray chunk;
        while (!in.atEnd()) {
            chunk = in.read(4 * 1024 * 1024);
            if (chunk.isEmpty() || out.write(chunk) != chunk.size()) {
                out.cancelWriting();
                return in.error() != QFileDevice::NoError
                    ? QCoreApplication::translate("AppImageSetup", "The file can't be read. It may have been moved, or the drive taken out.")
                    : QCoreApplication::translate("AppImageSetup", "Loomra OS couldn't write to the Applications folder in your Home folder.");
            }
            done += chunk.size();
            const int percent = total > 0 ? int(done * 100 / total) : 100;
            if (percent != shown) {
                shown = percent;
                progress(percent);
            }
        }
        if (!out.commit()) {
            return QCoreApplication::translate("AppImageSetup", "Loomra OS couldn't write to the Applications folder in your Home folder.");
        }
    }
    QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                      | QFileDevice::ReadOther | QFileDevice::ExeOther);
    const QString placed = canonical(target);

    // The older version goes, if it was in Applications and is not the
    // file just installed or opened.
    if (!previous.isEmpty() && previous != placed && previous != source && previous.startsWith(canonical(folder) + QLatin1Char('/'))) {
        QFile::remove(previous);
    }

    removeIcons(info.id);
    const QString icon = installIcon(info.iconFile, info.id);

    static const QStringList copied = {QStringLiteral("Name"),           QStringLiteral("GenericName"),    QStringLiteral("Comment"),
                                       QStringLiteral("Keywords"),       QStringLiteral("Categories"),     QStringLiteral("MimeType"),
                                       QStringLiteral("StartupWMClass"), QStringLiteral("StartupNotify"),  QStringLiteral("Terminal"),
                                       QStringLiteral("SingleMainWindow"), QStringLiteral("PrefersNonDefaultGPU")};
    QStringList lines = {QStringLiteral("[Desktop Entry]"), QStringLiteral("Type=Application")};
    bool named = false;
    for (const QString &line : info.entryLines) {
        const QString key = line.section(QLatin1Char('='), 0, 0).trimmed();
        if (copied.contains(key.section(QLatin1Char('['), 0, 0))) {
            lines << line;
            named = named || key == QLatin1String("Name");
        }
    }
    if (!named) {
        lines.insert(2, QStringLiteral("Name=") + entryValue(info.name));
    }
    const QRegularExpression fieldCode(QStringLiteral("%[fFuU]"));
    const QString codes = fieldCode.match(info.exec).captured(0);
    QString exec = execArgument(placed);
    if (!fuseWorks()) {
        exec = QStringLiteral("env APPIMAGE_EXTRACT_AND_RUN=1 ") + exec;
    }
    if (!codes.isEmpty()) {
        exec += QLatin1Char(' ') + codes;
    }
    lines << QStringLiteral("Exec=") + exec;
    lines << QStringLiteral("TryExec=") + entryValue(placed);
    lines << QStringLiteral("Icon=") + entryValue(icon.isEmpty() ? QStringLiteral("application-x-executable") : icon);
    if (!info.version.isEmpty()) {
        lines << QStringLiteral("X-AppImage-Version=") + entryValue(info.version);
    }
    lines << QStringLiteral("X-WildOS-AppImage=") + info.id;
    lines << QStringLiteral("X-WildOS-AppImage-File=") + entryValue(placed);

    QDir().mkpath(launchersFolder());
    QSaveFile launcher(launcherPath(info.id));
    if (!launcher.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return QCoreApplication::translate("AppImageSetup", "Loomra OS couldn't add it to Start.");
    }
    launcher.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    if (!launcher.commit()) {
        return QCoreApplication::translate("AppImageSetup", "Loomra OS couldn't add it to Start.");
    }
    QFile::setPermissions(launcherPath(info.id), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                                     | QFileDevice::ReadOther);

    // Files it opens are offered to it in Open with, and Start sees it
    // straight away.
    if (!QStandardPaths::findExecutable(QStringLiteral("update-desktop-database")).isEmpty()) {
        QProcess::execute(QStringLiteral("update-desktop-database"), {QStringLiteral("-q"), launchersFolder()});
    }
    if (!QStandardPaths::findExecutable(QStringLiteral("kbuildsycoca6")).isEmpty()) {
        QProcess::startDetached(QStringLiteral("kbuildsycoca6"), {});
    }
    if (installedFile) {
        *installedFile = placed;
    }
    progress(100);
    return {};
}

QString runnablePath(const QString &program)
{
    if (::access(QFile::encodeName(program).constData(), X_OK) == 0) {
        return program;
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/wildos-appbridge/run");
    QDir().mkpath(folder);
    const auto old = QDir(folder).entryInfoList(QDir::Files);
    for (const QFileInfo &file : old) {
        if (file.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 3600) {
            QFile::remove(file.absoluteFilePath());
        }
    }
    const QString copy = folder + QLatin1Char('/') + QFileInfo(program).fileName();
    QFile::remove(copy);
    if (!QFile::copy(program, copy) || !QFile::setPermissions(copy, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
        || ::access(QFile::encodeName(copy).constData(), X_OK) != 0) {
        QFile::remove(copy);
        return {};
    }
    return copy;
}

QString placeText(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    const QString dir = QFileInfo(path).absolutePath();
    const QList<std::pair<QStandardPaths::StandardLocation, QString>> places = {
        {QStandardPaths::DownloadLocation, QCoreApplication::translate("Bridge", "Downloads")},
        {QStandardPaths::DesktopLocation, QCoreApplication::translate("Bridge", "Desktop")},
        {QStandardPaths::DocumentsLocation, QCoreApplication::translate("Bridge", "Documents")},
        {QStandardPaths::HomeLocation, QCoreApplication::translate("Bridge", "Home")},
    };
    for (const auto &[location, place] : places) {
        if (dir == QStandardPaths::writableLocation(location)) {
            return QCoreApplication::translate("Bridge", "%1, from your %2 folder").arg(name, place);
        }
    }
    return QCoreApplication::translate("Bridge", "%1, from %2").arg(name, QFileInfo(dir).fileName().isEmpty() ? dir : QFileInfo(dir).fileName());
}
}

QString AppImageSetup::s_path;
bool AppImageSetup::s_safeBox = false;

void AppImageSetup::setFile(const QString &path, bool safeBox)
{
    s_path = path;
    s_safeBox = safeBox;
}

AppImageSetup::AppImageSetup(QObject *parent)
    : QObject(parent)
    , m_path(QFileInfo(s_path).absoluteFilePath())
    , m_safeBox(s_safeBox && !QStandardPaths::findExecutable(QStringLiteral("wildos-safebox")).isEmpty())
    , m_dir(std::make_unique<QTemporaryDir>())
{
    QString version;
    nameFromFile(QFileInfo(m_path).fileName(), &m_info.name, &version);
    const QString path = m_path;
    const QString dir = m_dir->path();
    QThread *thread = QThread::create([this, path, dir] {
        const AppImageInfo info = AppImageFiles::read(path, dir);
        const AppImageFiles::Installed before = AppImageFiles::installed(info.id);
        QMetaObject::invokeMethod(this, [this, info, before] {
            m_info = info;
            m_installed = before;
            Q_EMIT infoChanged();
            if (!m_info.elf) {
                setState(QStringLiteral("cannot"), tr("This file isn't an app that can be installed."));
            } else if (!AppImageFiles::canRunHere(m_info)) {
                setState(QStringLiteral("cannot"), tr("%1 is made for a different type of processor, so it can't run on this PC. "
                                                      "Download the version marked x86_64 or amd64 instead.")
                                                       .arg(m_info.name));
            } else {
                setState(QStringLiteral("ask"));
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

QString AppImageSetup::iconUrl() const
{
    return m_info.iconFile.isEmpty() ? QString() : QUrl::fromLocalFile(m_info.iconFile).toString();
}

QString AppImageSetup::fromText() const
{
    return AppImageFiles::placeText(m_path);
}

bool AppImageSetup::sameVersion() const
{
    return m_installed.exists() && !m_info.version.isEmpty() && m_installed.version == m_info.version && QFileInfo::exists(m_installed.file);
}

bool AppImageSetup::isInstalledCopy() const
{
    return m_installed.exists() && !m_installed.file.isEmpty() && canonical(m_installed.file) == canonical(m_path);
}

void AppImageSetup::setState(const QString &state, const QString &message)
{
    m_state = state;
    m_message = message;
    Q_EMIT stateChanged();
}

void AppImageSetup::install()
{
    if (m_state != QLatin1String("ask") && m_state != QLatin1String("failed") && m_state != QLatin1String("done")) {
        return;
    }
    m_progress = 0;
    Q_EMIT progressChanged();
    setState(QStringLiteral("installing"));
    const AppImageInfo info = m_info;
    QThread *thread = QThread::create([this, info] {
        QString placed;
        const QString error = AppImageFiles::install(info, [this](int percent) {
            QMetaObject::invokeMethod(this, [this, percent] {
                m_progress = percent;
                Q_EMIT progressChanged();
            }, Qt::QueuedConnection);
        }, &placed);
        QMetaObject::invokeMethod(this, [this, error, placed] {
            if (error.isEmpty()) {
                m_installedFile = placed;
                m_installed = AppImageFiles::installed(m_info.id);
                Q_EMIT infoChanged();
                setState(QStringLiteral("done"));
            } else {
                setState(QStringLiteral("failed"), error);
            }
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void AppImageSetup::runOnce()
{
    const QByteArray encoded = QFile::encodeName(m_path);
    if (::access(encoded.constData(), X_OK) != 0 && QFileInfo(m_path).ownerId() == ::getuid()) {
        QFile::setPermissions(m_path, QFile::permissions(m_path) | QFileDevice::ExeOwner);
    }
    const QString program = AppImageFiles::runnablePath(m_path);
    if (program.isEmpty()) {
        setState(QStringLiteral("cannot"), tr("%1 can't run from here. Copy it to a folder in Home, such as Downloads, and try again.").arg(QFileInfo(m_path).fileName()));
        return;
    }
    AppImageFiles::run(program);
    close();
}

void AppImageSetup::runInSafeBox()
{
    QProcess::startDetached(QStringLiteral("wildos-safebox"), {m_path}, QFileInfo(m_path).absolutePath());
    close();
}

void AppImageSetup::openApp()
{
    const QString file = !m_installedFile.isEmpty() ? m_installedFile : m_installed.file;
    if (!file.isEmpty()) {
        AppImageFiles::run(file);
    }
    close();
}

void AppImageSetup::close()
{
    QCoreApplication::quit();
}

void AppImageSetup::setDialogGeometry(QQuickWindow *window, const QRectF &rect, qreal radius)
{
    Bridge::shapeWindow(window, rect, radius);
}
