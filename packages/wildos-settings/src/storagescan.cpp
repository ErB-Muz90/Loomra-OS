#include "storagescan.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace StorageScan
{

namespace
{
// Deeper than any real tree; only a loop of bind mounts would get here.
constexpr int maxDepth = 256;
// The biggest-folders lists show this many; more only costs memory.
constexpr int keepChildren = 40;

// The mount points below the walked folders. Walks step around them
// without even a stat, because a stat on a network share that has gone away
// can hang.
QSet<QByteArray> mountPoints()
{
    QSet<QByteArray> out;
    QFile file(QStringLiteral("/proc/self/mounts"));
    if (!file.open(QIODevice::ReadOnly)) {
        return out;
    }
    for (const QByteArray &line : file.readAll().split('\n')) {
        const QList<QByteArray> f = line.split(' ');
        if (f.size() < 2) {
            continue;
        }
        // The kernel writes spaces and the like in mount points as \040.
        QByteArray path;
        const QByteArray &raw = f.at(1);
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (raw.at(i) == '\\' && i + 3 < raw.size()) {
                path.append(char(raw.mid(i + 1, 3).toInt(nullptr, 8)));
                i += 3;
            } else {
                path.append(raw.at(i));
            }
        }
        out.insert(path);
    }
    return out;
}

void keepBiggest(QList<Walker::Child> &list)
{
    std::sort(list.begin(), list.end(), [](const Walker::Child &a, const Walker::Child &b) {
        return a.bytes > b.bytes;
    });
    if (list.size() > keepChildren) {
        list.resize(keepChildren);
    }
}

QVariantMap childMap(const Walker::Child &c)
{
    return {{QStringLiteral("name"), c.name},
            {QStringLiteral("path"), c.path},
            {QStringLiteral("bytes"), c.bytes},
            {QStringLiteral("dir"), c.dir}};
}

bool exists(const QString &path)
{
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}
}

Walker::Walker(const std::atomic_bool *cancel, std::atomic<qint64> *progress)
    : m_cancel(cancel)
    , m_progress(progress)
{
}

qint64 Walker::counted(const struct stat &st)
{
    if (st.st_nlink > 1 && !S_ISDIR(st.st_mode)) {
        const QPair<quint64, quint64> key(quint64(st.st_dev), quint64(st.st_ino));
        if (m_seen.contains(key)) {
            return 0;
        }
        m_seen.insert(key);
    }
    const qint64 bytes = qint64(st.st_blocks) * 512;
    if (m_progress) {
        m_progress->fetch_add(bytes, std::memory_order_relaxed);
    }
    return bytes;
}

void Walker::walk(const QString &root, const QString &rootCategory, const QHash<QString, QString> &claims, Tally &out,
                  bool listRoot)
{
    const QByteArray path = QFile::encodeName(QDir::cleanPath(root));
    struct stat st;
    if (::lstat(path.constData(), &st) != 0) {
        return;
    }
    QHash<QByteArray, QString> byPath;
    for (auto it = claims.cbegin(); it != claims.cend(); ++it) {
        byPath.insert(QFile::encodeName(QDir::cleanPath(it.key())), it.value());
    }
    // A root inside a claimed folder (a subvolume mounted there) belongs
    // to that claim, as it would have had the walk gone down into it.
    QString category = rootCategory;
    for (QByteArray up = path; !up.isEmpty(); up = up.left(std::max<qsizetype>(up.lastIndexOf('/'), 0))) {
        if (byPath.contains(up)) {
            category = byPath.value(up);
            break;
        }
    }
    const qint64 own = counted(st);
    if (!S_ISDIR(st.st_mode)) {
        out.bytes[category] += own;
        return;
    }
    QList<Child> *children = listRoot || byPath.contains(path) ? &out.children[QFile::decodeName(path)] : nullptr;
    const qint64 below = walkDir(path, st.st_dev, category, byPath, out, children, 0);
    if (below < 0) {
        out.unreadable.insert(QFile::decodeName(path));
    }
    out.bytes[category] += own + std::max<qint64>(below, 0);
}

qint64 Walker::walkDir(const QByteArray &path, dev_t dev, const QString &category, const QHash<QByteArray, QString> &claims,
                       Tally &out, QList<Child> *children, int depth)
{
    if (depth > maxDepth || cancelled()) {
        return 0;
    }
    const int fd = ::open(path.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    DIR *dir = ::fdopendir(fd);
    if (!dir) {
        ::close(fd);
        return -1;
    }
    // The folder is read to the end and closed before going down into it,
    // so a deep tree holds one descriptor, not one per level.
    struct Entry {
        QByteArray name;
        struct stat st;
    };
    QList<Entry> subdirs;
    qint64 total = 0;
    while (struct dirent *e = ::readdir(dir)) {
        const char *name = e->d_name;
        if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0))) {
            continue;
        }
        const QByteArray childPath = path + (path.endsWith('/') ? "" : "/") + name;
        if (m_mountPoints.contains(childPath)) {
            continue;
        }
        struct stat st;
        if (::fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0 || st.st_dev != dev) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            subdirs.append({QByteArray(name), st});
            continue;
        }
        const qint64 bytes = counted(st);
        total += bytes;
        if (children) {
            children->append({QFile::decodeName(name), QFile::decodeName(childPath), bytes, false});
        }
    }
    ::closedir(dir);

    for (const Entry &sub : std::as_const(subdirs)) {
        if (cancelled()) {
            break;
        }
        const QByteArray childPath = path + (path.endsWith('/') ? "" : "/") + sub.name;
        const qint64 own = counted(sub.st);
        const auto claim = claims.constFind(childPath);
        if (claim != claims.cend() && *claim != category) {
            QList<Child> *list = &out.children[QFile::decodeName(childPath)];
            const qint64 below = walkDir(childPath, dev, *claim, claims, out, list, depth + 1);
            if (below < 0) {
                out.unreadable.insert(QFile::decodeName(childPath));
            }
            out.bytes[*claim] += own + std::max<qint64>(below, 0);
            continue;
        }
        QList<Child> *list = m_listed.contains(childPath) ? &out.children[QFile::decodeName(childPath)] : nullptr;
        const qint64 bytes = own + std::max<qint64>(walkDir(childPath, dev, category, claims, out, list, depth + 1), 0);
        total += bytes;
        if (children) {
            children->append({QFile::decodeName(sub.name), QFile::decodeName(childPath), bytes, true});
        }
    }
    if (children) {
        keepBiggest(*children);
    }
    return total;
}

void Walker::setMountPoints(const QSet<QByteArray> &points)
{
    m_mountPoints = points;
}

void Walker::setListed(const QStringList &paths)
{
    m_listed.clear();
    for (const QString &p : paths) {
        m_listed.insert(QFile::encodeName(QDir::cleanPath(p)));
    }
}

qint64 dpkgInstalledBytes(const QString &statusPath, int *count, QList<QPair<QString, qint64>> *largest)
{
    QFile file(statusPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    qint64 total = 0;
    int n = 0;
    QList<QPair<QString, qint64>> sizes;
    QString package;
    bool installed = false;
    qint64 size = 0;
    auto finish = [&] {
        if (installed && !package.isEmpty()) {
            total += size;
            ++n;
            if (largest) {
                sizes.append({package, size});
            }
        }
        package.clear();
        installed = false;
        size = 0;
    };
    while (!file.atEnd()) {
        const QByteArray line = file.readLine().trimmed();
        if (line.isEmpty()) {
            finish();
        } else if (line.startsWith("Package: ")) {
            package = QString::fromUtf8(line.mid(9));
        } else if (line.startsWith("Status: ")) {
            installed = line.endsWith(" installed");
        } else if (line.startsWith("Installed-Size: ")) {
            // dpkg keeps it in KiB.
            size = line.mid(16).toLongLong() * 1024;
        }
    }
    finish();
    if (count) {
        *count = n;
    }
    if (largest) {
        // Multi-arch packages (the i386 half of a game's libraries) share a
        // name; they are added up as one.
        QHash<QString, qint64> merged;
        for (const auto &s : std::as_const(sizes)) {
            merged[s.first] += s.second;
        }
        largest->clear();
        for (auto it = merged.cbegin(); it != merged.cend(); ++it) {
            largest->append({it.key(), it.value()});
        }
        std::sort(largest->begin(), largest->end(), [](const auto &a, const auto &b) {
            return a.second > b.second;
        });
        if (largest->size() > 10) {
            largest->resize(10);
        }
    }
    return total;
}

qint64 humanBytes(const QString &text)
{
    // flatpak prints sizes for people, in GLib's units of 1000.
    static const QRegularExpression re(QStringLiteral("^\\s*([0-9]+(?:[.,][0-9]+)?)\\s*(bytes|[kMGT]B)?\\s*$"));
    // GLib puts a no-break space between number and unit.
    QString plain = text;
    plain.replace(QChar(0x00a0), QLatin1Char(' '));
    const QRegularExpressionMatch m = re.match(plain);
    if (!m.hasMatch()) {
        return 0;
    }
    double value = m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    const QString unit = m.captured(2);
    const QString units = QStringLiteral("kMGT");
    if (unit.size() == 2) {
        for (qsizetype i = 0; i <= units.indexOf(unit.at(0)); ++i) {
            value *= 1000;
        }
    }
    return qint64(value);
}

QStringList steamLibraries(const QString &home)
{
    QStringList out;
    const QString main = home + QStringLiteral("/.local/share/Steam");
    if (QFileInfo(main + QStringLiteral("/steamapps")).isDir()) {
        out << main;
    }
    // Libraries on other drives are listed in libraryfolders.vdf as
    // "path"		"/mnt/games/SteamLibrary".
    QFile file(main + QStringLiteral("/steamapps/libraryfolders.vdf"));
    if (file.open(QIODevice::ReadOnly)) {
        static const QRegularExpression re(QStringLiteral("\"path\"\\s+\"([^\"]+)\""));
        auto it = re.globalMatch(QString::fromUtf8(file.readAll()));
        while (it.hasNext()) {
            const QString path = QDir::cleanPath(it.next().captured(1).replace(QStringLiteral("\\\\"), QStringLiteral("\\")));
            if (!out.contains(path) && QFileInfo(main).canonicalFilePath() != QFileInfo(path).canonicalFilePath()
                && QFileInfo(path + QStringLiteral("/steamapps")).isDir()) {
                out << path;
            }
        }
    }
    return out;
}

namespace
{
// Steam's own name and size for each game in a library, from its
// appmanifest files, which is what Steam's Storage manager shows too.
QVariantList steamGames(const QString &library)
{
    QVariantList out;
    static const QRegularExpression nameRe(QStringLiteral("\"name\"\\s+\"([^\"]*)\""));
    static const QRegularExpression sizeRe(QStringLiteral("\"SizeOnDisk\"\\s+\"(\\d+)\""));
    static const QRegularExpression dirRe(QStringLiteral("\"installdir\"\\s+\"([^\"]*)\""));
    QDirIterator it(library + QStringLiteral("/steamapps"), {QStringLiteral("appmanifest_*.acf")}, QDir::Files);
    while (it.hasNext()) {
        QFile file(it.next());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString text = QString::fromUtf8(file.read(64 * 1024));
        const QString name = nameRe.match(text).captured(1);
        const qint64 bytes = sizeRe.match(text).captured(1).toLongLong();
        const QString folder = library + QStringLiteral("/steamapps/common/") + dirRe.match(text).captured(1);
        // A game whose folder is a link to another drive (one shared with
        // Windows, say) is not using this one.
        if (name.isEmpty() || bytes <= 0 || !QFileInfo(folder).isDir() || QFileInfo(folder).isSymLink()) {
            continue;
        }
        out.append(QVariantMap{{QStringLiteral("name"), name},
                               {QStringLiteral("path"), folder},
                               {QStringLiteral("bytes"), bytes},
                               {QStringLiteral("dir"), true}});
    }
    return out;
}

QVariantList flatpakApps(bool user)
{
    QVariantList out;
    QProcess process;
    process.start(QStringLiteral("flatpak"), {QStringLiteral("list"), QStringLiteral("--app"), user ? QStringLiteral("--user") : QStringLiteral("--system"),
                                              QStringLiteral("--columns=name,application,size")});
    if (!process.waitForFinished(20000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        process.kill();
        return out;
    }
    for (const QString &line : QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList f = line.split(QLatin1Char('\t'));
        if (f.size() < 3) {
            continue;
        }
        out.append(QVariantMap{{QStringLiteral("name"), f.at(0).isEmpty() ? f.at(1) : f.at(0)},
                               {QStringLiteral("app"), f.at(1)},
                               {QStringLiteral("bytes"), humanBytes(f.at(2))},
                               {QStringLiteral("dir"), false}});
    }
    return out;
}

void sortBySize(QVariantList &list, int keep)
{
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("bytes")).toLongLong() > b.toMap().value(QStringLiteral("bytes")).toLongLong();
    });
    if (keep > 0 && list.size() > keep) {
        list.resize(keep);
    }
}

// Swap files on this drive, from /proc/swaps. A swap partition is a drive
// of its own and not counted here.
qint64 swapFiles(const Places &places)
{
    QFile file(places.swaps);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    qint64 total = 0;
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> f = lines.at(i).simplified().split(' ');
        if (f.size() < 2 || f.at(1) != "file") {
            continue;
        }
        const QString path = QString::fromUtf8(f.at(0)).replace(QStringLiteral("\\040"), QStringLiteral(" "));
        struct stat st;
        if (places.onDrive(path) && ::lstat(QFile::encodeName(path).constData(), &st) == 0) {
            total += qint64(st.st_blocks) * 512;
        }
    }
    return total;
}
}

Places placesFor(const QString &mount, bool systemDrive)
{
    Places p;
    p.mount = mount;
    p.systemDrive = systemDrive;
    p.home = QFileInfo(QDir::homePath()).canonicalFilePath();
    const QList<QPair<QString, QStandardPaths::StandardLocation>> folders = {
        {QStringLiteral("documents"), QStandardPaths::DocumentsLocation},
        {QStringLiteral("pictures"), QStandardPaths::PicturesLocation},
        {QStringLiteral("videos"), QStandardPaths::MoviesLocation},
        {QStringLiteral("music"), QStandardPaths::MusicLocation},
        {QStringLiteral("downloads"), QStandardPaths::DownloadLocation},
        {QStringLiteral("desktop"), QStandardPaths::DesktopLocation},
    };
    for (const auto &f : folders) {
        // Canonical, as the walk meets it: a Documents that is a link to
        // another drive is measured there.
        const QString path = QFileInfo(QStandardPaths::writableLocation(f.second)).canonicalFilePath();
        // A folder pointed at the home folder itself would take all of it.
        if (!path.isEmpty() && path != QDir::cleanPath(p.home)) {
            p.userFolders.insert(f.first, path);
        }
    }
    // Everyone who can sign in: the same range Settings > Other users lists.
    QFile passwd(QStringLiteral("/etc/passwd"));
    if (passwd.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : passwd.readAll().split('\n')) {
            const QList<QByteArray> f = line.split(':');
            if (f.size() < 7) {
                continue;
            }
            const int uid = f.at(2).toInt();
            const QString dir = QDir::cleanPath(QString::fromUtf8(f.at(5)));
            if (uid < 1000 || uid >= 60000 || dir == QDir::cleanPath(p.home) || !QFileInfo(dir).isDir()) {
                continue;
            }
            const QString full = QString::fromUtf8(f.at(4)).section(QLatin1Char(','), 0, 0);
            p.otherHomes.append({dir, full.isEmpty() ? QString::fromUtf8(f.at(0)) : full});
        }
    }
    const QByteArray device = QStorageInfo(mount).device();
    p.onDrive = [device](const QString &path) {
        if (!exists(path)) {
            return false;
        }
        const QStorageInfo info(path);
        return info.isValid() && info.device() == device;
    };
    return p;
}

QVariantMap scan(const Places &places, const std::atomic_bool *cancel, std::atomic<qint64> *progress)
{
    const auto onDrive = places.onDrive ? places.onDrive : [](const QString &path) {
        return exists(path);
    };
    QVariantMap result;
    result[QStringLiteral("mount")] = places.mount;

    struct statvfs vfs;
    qint64 total = 0, free = 0, reserved = 0;
    if (::statvfs(QFile::encodeName(places.mount).constData(), &vfs) == 0) {
        total = qint64(vfs.f_blocks) * qint64(vfs.f_frsize);
        free = qint64(vfs.f_bavail) * qint64(vfs.f_frsize);
        // ext4 keeps 5% for root; Windows counts that as reserved too.
        reserved = qint64(vfs.f_bfree - vfs.f_bavail) * qint64(vfs.f_frsize);
    }
    const qint64 used = total - free;
    result[QStringLiteral("total")] = total;
    result[QStringLiteral("used")] = used;
    result[QStringLiteral("free")] = free;

    Walker walker(cancel, progress);
    const QSet<QByteArray> points = mountPoints();
    walker.setMountPoints(points);
    Walker::Tally tally;

    const bool homeHere = !places.home.isEmpty() && onDrive(places.home);
    QHash<QString, QString> claims;
    QStringList steam;
    // A folder moved to another drive (Documents on D:, as Windows allows)
    // counts on that drive.
    for (auto it = places.userFolders.cbegin(); it != places.userFolders.cend(); ++it) {
        if (onDrive(it.value())) {
            claims.insert(it.value(), it.key());
        }
    }
    if (homeHere) {
        claims.insert(places.home + QStringLiteral("/.cache"), QStringLiteral("temp/caches"));
        claims.insert(places.home + QStringLiteral("/.local/share/Trash"), QStringLiteral("temp/bin"));
        claims.insert(places.home + QStringLiteral("/.local/share/flatpak"), QStringLiteral("apps/flatpak"));
    }
    if (!places.home.isEmpty()) {
        for (const QString &library : steamLibraries(places.home)) {
            if (onDrive(library)) {
                steam << library;
                claims.insert(library + QStringLiteral("/steamapps"), QStringLiteral("apps/games"));
            }
        }
    }
    QStringList people;
    for (const auto &other : places.otherHomes) {
        if (onDrive(other.first)) {
            people << other.first;
            claims.insert(other.first, QStringLiteral("people/") + other.first);
        }
    }
    // The containers app data sits in: the Other list names what is
    // inside them (.local/share/Steam) rather than only ".local".
    QStringList containers;
    for (const char *c : {"/.local", "/.local/share", "/.var", "/.var/app"}) {
        containers << places.home + QLatin1String(c);
    }
    walker.setListed(containers);

    bool restoreKnown = true;
    if (places.systemDrive) {
        if (homeHere) {
            walker.walk(places.home, QStringLiteral("other"), claims, tally);
        }
        for (const QString &home : std::as_const(people)) {
            walker.walk(home, QStringLiteral("people/") + home, claims, tally, false);
        }
        // Folders and Steam libraries kept elsewhere on this drive, outside
        // the home folder walk.
        for (auto it = claims.cbegin(); it != claims.cend(); ++it) {
            const bool own = it.value() == QStringLiteral("apps/games") || places.userFolders.contains(it.value());
            if (own && !(homeHere && it.key().startsWith(places.home + QLatin1Char('/'))) && !walker.cancelled()) {
                walker.walk(it.key(), it.value(), claims, tally, false);
            }
        }
        QHash<QString, QString> systemClaims = claims;
        for (const QString &t : places.systemTemp) {
            systemClaims.insert(t, t.endsWith(QLatin1String("/journal")) ? QStringLiteral("temp/logs")
                                       : t.endsWith(QLatin1String("/archives")) ? QStringLiteral("temp/updates")
                                                                                 : QStringLiteral("temp/tmp"));
        }
        systemClaims.insert(places.systemFlatpak, QStringLiteral("apps/flatpak"));
        systemClaims.insert(places.winmode, QStringLiteral("apps/winmode"));
        systemClaims.insert(places.restorePoints, QStringLiteral("system/restorePoints"));
        QStringList roots;
        for (const QString &root : places.systemRoots) {
            if (onDrive(root)) {
                roots << root;
            }
        }
        // Btrfs installs mount subvolumes of the same drive inside these
        // (/var/log, /var/cache, Windows mode's disk); each is walked on
        // its own, as the walks above stop at them.
        for (const QByteArray &point : std::as_const(points)) {
            const QString path = QFile::decodeName(point);
            const bool inside = std::any_of(places.systemRoots.cbegin(), places.systemRoots.cend(), [&path](const QString &root) {
                return path.startsWith(root + QLatin1Char('/'));
            });
            if (inside && onDrive(path)) {
                roots << path;
            }
        }
        for (const QString &root : std::as_const(roots)) {
            if (!walker.cancelled()) {
                walker.walk(root, QStringLiteral("system/files"), systemClaims, tally, false);
            }
        }
        for (const QString &root : places.tempRoots) {
            if (onDrive(root) && !walker.cancelled()) {
                walker.walk(root, QStringLiteral("temp/tmp"), {}, tally, false);
            }
        }
        if (tally.unreadable.contains(QDir::cleanPath(places.restorePoints))) {
            restoreKnown = false;
        }
        // Btrfs restore points are subvolumes of their own: what each one
        // holds alone takes root to measure, so they are not counted here.
        if (exists(places.btrfsSnapshots + QStringLiteral("/index.json")) && onDrive(places.btrfsSnapshots)) {
            restoreKnown = false;
        }
    } else {
        walker.walk(places.mount, QStringLiteral("other"), claims, tally);
    }

    if (walker.cancelled()) {
        result[QStringLiteral("cancelled")] = true;
        return result;
    }

    QHash<QString, qint64> &b = tally.bytes;
    int packageCount = 0;
    QList<QPair<QString, qint64>> largest;
    if (places.systemDrive) {
        b[QStringLiteral("apps/packages")] = dpkgInstalledBytes(places.dpkgStatus, &packageCount, &largest);
        b[QStringLiteral("system/swap")] = swapFiles(places);
    }
    b[QStringLiteral("system/reserved")] = reserved;

    auto part = [&b](const QString &key, const QString &name, bool known = true, int count = -1) {
        QVariantMap p{{QStringLiteral("key"), name}, {QStringLiteral("bytes"), b.value(key)}, {QStringLiteral("known"), known}};
        if (count >= 0) {
            p[QStringLiteral("count")] = count;
        }
        return p;
    };
    auto sum = [](const QVariantList &parts) {
        qint64 s = 0;
        for (const QVariant &p : parts) {
            s += p.toMap().value(QStringLiteral("bytes")).toLongLong();
        }
        return s;
    };
    auto allKnown = [](const QVariantList &parts) {
        return std::all_of(parts.cbegin(), parts.cend(), [](const QVariant &p) {
            return p.toMap().value(QStringLiteral("known")).toBool();
        });
    };
    auto children = [&tally](const QString &path) {
        QVariantList out;
        for (const Walker::Child &c : tally.children.value(QDir::cleanPath(path))) {
            out.append(childMap(c));
        }
        return out;
    };

    QVariantList categories;
    auto add = [&categories](const QString &key, qint64 bytes, bool known, const QVariantList &parts, const QVariantMap &extra = {}) {
        QVariantMap c = extra;
        c[QStringLiteral("key")] = key;
        c[QStringLiteral("bytes")] = bytes;
        c[QStringLiteral("known")] = known;
        c[QStringLiteral("parts")] = parts;
        categories.append(c);
    };

    // Apps and features: packages, Flatpaks, games and Windows mode, with
    // the biggest of each for its page.
    {
        QVariantList parts;
        if (places.systemDrive) {
            parts << part(QStringLiteral("apps/packages"), QStringLiteral("packages"), true, packageCount);
        }
        parts << part(QStringLiteral("apps/flatpak"), QStringLiteral("flatpak")) << part(QStringLiteral("apps/games"), QStringLiteral("games"));
        if (places.systemDrive && exists(places.winmode)) {
            parts << part(QStringLiteral("apps/winmode"), QStringLiteral("winmode"));
        }
        QVariantMap extra;
        QVariantList flatpaks;
        if (places.systemDrive && places.askFlatpak) {
            if (homeHere) {
                flatpaks << flatpakApps(true);
            }
            flatpaks << flatpakApps(false);
            sortBySize(flatpaks, 12);
        }
        QVariantList games;
        for (const QString &library : std::as_const(steam)) {
            games << steamGames(library);
        }
        sortBySize(games, 12);
        QVariantList packages;
        for (const auto &p : std::as_const(largest)) {
            packages.append(QVariantMap{{QStringLiteral("name"), p.first}, {QStringLiteral("bytes"), p.second}});
        }
        extra[QStringLiteral("flatpaks")] = flatpaks;
        extra[QStringLiteral("games")] = games;
        extra[QStringLiteral("packages")] = packages;
        add(QStringLiteral("apps"), sum(parts), true, parts, extra);
    }

    {
        QVariantList parts;
        parts << part(QStringLiteral("temp/caches"), QStringLiteral("caches")) << part(QStringLiteral("temp/bin"), QStringLiteral("bin"));
        if (places.systemDrive) {
            parts << part(QStringLiteral("temp/updates"), QStringLiteral("updates")) << part(QStringLiteral("temp/tmp"), QStringLiteral("tmp"))
                  << part(QStringLiteral("temp/logs"), QStringLiteral("logs"));
        }
        add(QStringLiteral("temp"), sum(parts), true, parts);
    }

    for (auto it = places.userFolders.cbegin(); it != places.userFolders.cend(); ++it) {
        if (!claims.contains(it.value())) {
            continue;
        }
        const qint64 bytes = b.value(it.key());
        add(it.key(), bytes, !tally.unreadable.contains(it.value()), {},
            {{QStringLiteral("path"), it.value()}, {QStringLiteral("items"), children(it.value())}});
    }

    if (!people.isEmpty()) {
        QVariantList parts;
        for (const auto &other : places.otherHomes) {
            if (!people.contains(other.first)) {
                continue;
            }
            // A home folder only its owner can open (Debian's default) is
            // not counted rather than counted as empty.
            const bool known = !tally.unreadable.contains(QDir::cleanPath(other.first));
            parts.append(QVariantMap{{QStringLiteral("key"), QStringLiteral("person")},
                                     {QStringLiteral("name"), other.second},
                                     {QStringLiteral("path"), other.first},
                                     {QStringLiteral("bytes"), known ? b.value(QStringLiteral("people/") + other.first) : 0},
                                     {QStringLiteral("known"), known}});
        }
        add(QStringLiteral("people"), sum(parts), allKnown(parts), parts);
    }

    {
        QVariantList parts;
        if (places.systemDrive) {
            parts << part(QStringLiteral("system/files"), QStringLiteral("files"));
            parts << part(QStringLiteral("system/restorePoints"), QStringLiteral("restorePoints"), restoreKnown);
            parts << part(QStringLiteral("system/swap"), QStringLiteral("swap"));
        }
        parts << part(QStringLiteral("system/reserved"), QStringLiteral("reserved"));
        add(QStringLiteral("system"), sum(parts), allKnown(parts), parts);
    }

    // Other: what was walked but belongs to nothing above, plus whatever
    // the drive uses that no walk reached (folders only root can read,
    // files outside the folders walked, restore points on Btrfs).
    {
        qint64 counted = 0;
        for (const QVariant &c : std::as_const(categories)) {
            counted += c.toMap().value(QStringLiteral("bytes")).toLongLong();
        }
        const qint64 files = b.value(QStringLiteral("other"));
        const qint64 rest = std::max<qint64>(0, used - counted - files);
        // The biggest of what was walked, with the containers opened up.
        QVariantList items;
        const QString root = places.systemDrive ? places.home : places.mount;
        std::function<void(const QString &)> collect = [&](const QString &dir) {
            for (const Walker::Child &c : tally.children.value(QDir::cleanPath(dir))) {
                if (c.dir && containers.contains(c.path) && tally.children.contains(c.path)) {
                    collect(c.path);
                    continue;
                }
                QVariantMap m = childMap(c);
                m[QStringLiteral("name")] = QDir(root).relativeFilePath(c.path);
                items.append(m);
            }
        };
        if (homeHere || !places.systemDrive) {
            collect(root);
        }
        sortBySize(items, 15);
        add(QStringLiteral("other"), files + rest, true,
            {QVariantMap{{QStringLiteral("key"), QStringLiteral("files")}, {QStringLiteral("bytes"), files}, {QStringLiteral("known"), true}},
             QVariantMap{{QStringLiteral("key"), QStringLiteral("rest")}, {QStringLiteral("bytes"), rest}, {QStringLiteral("known"), true}}},
            {{QStringLiteral("path"), root}, {QStringLiteral("items"), items}});
    }

    std::stable_sort(categories.begin(), categories.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("bytes")).toLongLong() > b.toMap().value(QStringLiteral("bytes")).toLongLong();
    });
    result[QStringLiteral("categories")] = categories;
    return result;
}

}
