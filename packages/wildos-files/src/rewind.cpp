#include "rewind.h"

#include "fileops.h"
#include "format.h"
#include "settings.h"

#include <KIO/CopyJob>
#include <KIO/FileCopyJob>
#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeDatabase>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>

#include <algorithm>
#include <cstdio>

namespace
{
const QString indexFile = QStringLiteral("/.snapshots/rewind/index.json");
const QString config = QStringLiteral("/etc/wildos/rewind.conf");
const QString saveHelper = QStringLiteral("/usr/libexec/wildos/rewind-save");
// Versions on the drive found this recently are not asked for again.
constexpr qint64 driveFresh = 5 * 60;

struct PcIndex {
    QString source;
    QString store;
    QList<QPair<QString, QDateTime>> snaps;
};

PcIndex readIndex()
{
    PcIndex out;
    QFile f(indexFile);
    if (!f.open(QIODevice::ReadOnly)) {
        return out;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    out.source = QDir::cleanPath(o.value(QStringLiteral("source")).toString());
    out.store = QDir::cleanPath(o.value(QStringLiteral("store")).toString());
    for (const QJsonValue &v : o.value(QStringLiteral("snapshots")).toArray()) {
        const QJsonObject s = v.toObject();
        out.snaps.append({QString::number(qint64(s.value(QStringLiteral("id")).toDouble())),
                          QDateTime::fromSecsSinceEpoch(qint64(s.value(QStringLiteral("time")).toDouble()))});
    }
    return out;
}

QString setting(const QString &key, const QString &fallback)
{
    QFile f(config);
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            const qsizetype eq = line.indexOf('=');
            if (eq > 0 && line.left(eq).trimmed() == key.toUtf8()) {
                return QString::fromUtf8(line.mid(eq + 1).trimmed());
            }
        }
    }
    return fallback;
}

bool backupConfigured()
{
    // Backup's own settings: drives/list is a JSON array, empty until a
    // drive is set up.
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/wildos/backup.conf"));
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray text = f.readAll();
    const qsizetype at = text.indexOf("list=");
    return at >= 0 && text.indexOf("uuid", at) > at;
}

QJsonObject parseOutput(QProcess *p)
{
    const QList<QByteArray> lines = p->readAllStandardOutput().trimmed().split('\n');
    return QJsonDocument::fromJson(lines.isEmpty() ? QByteArray() : lines.last()).object();
}

QString driveProblem(const QJsonObject &o)
{
    const QString state = o.value(QStringLiteral("state")).toString();
    if (state == QLatin1String("noDrive")) {
        return QCoreApplication::translate("Rewind", "Plug in your backup drive to go back this far.");
    }
    if (state == QLatin1String("needPassword")) {
        return QCoreApplication::translate("Rewind", "Open Backup and type its password to go back this far.");
    }
    if (state == QLatin1String("locked")) {
        return QCoreApplication::translate("Rewind", "The backup drive is busy. Try again in a few minutes.");
    }
    const QString error = o.value(QStringLiteral("error")).toString();
    return error.isEmpty() ? QCoreApplication::translate("Rewind", "The backup drive couldn't be read.") : error;
}

bool sameFile(const QFileInfo &a, double size, const QDateTime &mtime)
{
    return a.exists() && qint64(size) == a.size() && mtime.toSecsSinceEpoch() == a.lastModified().toSecsSinceEpoch();
}

void makeReadOnly(const QString &path)
{
    QFileInfo info(path);
    if (info.isDir() && !info.isSymLink()) {
        QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            if (!it.fileInfo().isDir()) {
                QFile::setPermissions(p, QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
            }
        }
        return;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
}

Rewind *s_instance = nullptr;
}

Rewind::Rewind(QObject *parent)
    : QObject(parent)
{
}

Rewind *Rewind::instance()
{
    if (!s_instance) {
        s_instance = new Rewind(QCoreApplication::instance());
    }
    return s_instance;
}

Rewind *Rewind::create(QQmlEngine *, QJSEngine *)
{
    Rewind *r = instance();
    QQmlEngine::setObjectOwnership(r, QQmlEngine::CppOwnership);
    return r;
}

bool Rewind::onThisPc() const
{
    return QFileInfo::exists(indexFile);
}

bool Rewind::onDrive() const
{
    return !backupProgram().isEmpty() && backupConfigured();
}

QString Rewind::backupProgram() const
{
    return QStandardPaths::findExecutable(QStringLiteral("wildos-backup"));
}

QList<QPair<QString, QDateTime>> Rewind::pcSnapshots() const
{
    return readIndex().snaps;
}

QString Rewind::pcPath(const QString &id, const QString &livePath) const
{
    const PcIndex pc = readIndex();
    const QString path = QDir::cleanPath(livePath);
    if (pc.source.isEmpty() || pc.store.isEmpty() || !path.startsWith(pc.source + QLatin1Char('/'))) {
        return {};
    }
    return pc.store + QLatin1Char('/') + id + path.mid(pc.source.size());
}

bool Rewind::covers(const QUrl &url) const
{
    if (!url.isLocalFile()) {
        return false;
    }
    const QString path = QDir::cleanPath(url.toLocalFile());
    const PcIndex pc = readIndex();
    const bool pcCovers = !pc.source.isEmpty() && path.startsWith(pc.source + QLatin1Char('/'));
    // Backup backs up the home folder and a few others: anything under
    // the home folder may be on the drive.
    return pcCovers || (onDrive() && path.startsWith(QDir::homePath() + QLatin1Char('/')));
}

QString Rewind::whenText(const QDateTime &when) const
{
    const qint64 secs = when.secsTo(QDateTime::currentDateTime());
    const QDate day = when.toLocalTime().date();
    const qint64 days = day.daysTo(QDate::currentDate());
    if (secs < 60) {
        return tr("Now");
    }
    if (secs < 3600) {
        return tr("%n minute(s) ago", "", int(secs / 60));
    }
    if (days == 0) {
        return tr("%n hour(s) ago", "", int(secs / 3600));
    }
    if (days == 1) {
        return tr("Yesterday");
    }
    if (days < 7) {
        return tr("%n day(s) ago", "", int(days));
    }
    if (days < 31) {
        return tr("%n week(s) ago", "", int(days / 7));
    }
    if (days < 365) {
        return tr("%n month(s) ago", "", qMax(1, int(days / 30)));
    }
    return tr("%n year(s) ago", "", int(days / 365));
}

QString Rewind::emptyText() const
{
    if (!onThisPc()) {
        return tr("Your backup drive keeps one each day.");
    }
    const QString every = setting(QStringLiteral("interval"), QStringLiteral("hour"));
    if (every == QLatin1String("15min")) {
        return tr("Rewind saves one every 15 minutes that a file has changed.");
    }
    if (every == QLatin1String("day")) {
        return tr("Rewind saves one each day that a file has changed.");
    }
    return tr("Rewind saves one each hour that a file has changed.");
}

QVariantList Rewind::versions(const QUrl &url) const
{
    if (!url.isLocalFile()) {
        return {};
    }
    const QString path = QDir::cleanPath(url.toLocalFile());
    const QFileInfo live(path);

    struct Candidate {
        QString source;
        QString snapshot;
        QDateTime time;
        double size;
        QDateTime mtime;
        bool dir;
        QString copy;
    };
    QList<Candidate> found;
    for (const auto &[id, time] : pcSnapshots()) {
        const QString copy = pcPath(id, path);
        const QFileInfo info(copy);
        if (!copy.isEmpty() && (info.exists() || info.isSymLink())) {
            found.append({QStringLiteral("pc"), id, time, double(info.size()), info.lastModified(), info.isDir(), copy});
        }
    }
    const auto drive = m_drive.constFind(path);
    if (drive != m_drive.constEnd()) {
        for (const QVariant &v : drive->list) {
            const QVariantMap m = v.toMap();
            found.append({QStringLiteral("drive"), m.value(QStringLiteral("snapshot")).toString(), m.value(QStringLiteral("time")).toDateTime(),
                          m.value(QStringLiteral("size")).toDouble(), m.value(QStringLiteral("mtime")).toDateTime(),
                          m.value(QStringLiteral("dir")).toBool(), QString()});
        }
    }
    std::sort(found.begin(), found.end(), [](const Candidate &a, const Candidate &b) {
        return a.time > b.time;
    });

    // From the newest back: what is the same as now is "Now"; each run of
    // copies of one version shows once, at the latest time it was seen,
    // from this PC when it is there (quicker than the drive).
    QList<Candidate> shown;
    for (const Candidate &c : std::as_const(found)) {
        if (!c.dir && sameFile(live, c.size, c.mtime)) {
            continue;
        }
        if (!shown.isEmpty() && !c.dir && shown.last().size == c.size && shown.last().mtime.toSecsSinceEpoch() == c.mtime.toSecsSinceEpoch()) {
            if (shown.last().source != QLatin1String("pc") && c.source == QLatin1String("pc")) {
                const QDateTime time = shown.last().time;
                shown.last() = c;
                shown.last().time = time;
            }
            continue;
        }
        shown.append(c);
    }
    QVariantList out;
    for (const Candidate &c : std::as_const(shown)) {
        out.append(QVariantMap{
            {QStringLiteral("source"), c.source},
            {QStringLiteral("snapshot"), c.snapshot},
            {QStringLiteral("time"), c.time},
            {QStringLiteral("label"), whenText(c.time)},
            {QStringLiteral("size"), c.size},
            {QStringLiteral("sizeText"), c.dir ? QString() : Format::size(qint64(c.size))},
            {QStringLiteral("dir"), c.dir},
            {QStringLiteral("path"), c.copy},
        });
    }
    return out;
}

bool Rewind::fetching(const QUrl &url) const
{
    return m_fetches.value(QDir::cleanPath(url.toLocalFile())) != nullptr;
}

void Rewind::fetch(const QUrl &url)
{
    if (!url.isLocalFile() || !onDrive()) {
        return;
    }
    const QString path = QDir::cleanPath(url.toLocalFile());
    const auto known = m_drive.constFind(path);
    if (m_fetches.value(path) || (known != m_drive.constEnd() && known->fetched.secsTo(QDateTime::currentDateTime()) < driveFresh)) {
        return;
    }
    auto *p = new QProcess(this);
    m_fetches.insert(path, p);
    connect(p, &QProcess::finished, this, [this, p, path, url](int, QProcess::ExitStatus) {
        p->deleteLater();
        m_fetches.remove(path);
        const QJsonObject o = parseOutput(p);
        if (o.value(QStringLiteral("state")).toString() == QLatin1String("ready")) {
            QVariantList list;
            for (const QJsonValue &v : o.value(QStringLiteral("versions")).toArray()) {
                const QJsonObject m = v.toObject();
                list.append(QVariantMap{
                    {QStringLiteral("snapshot"), m.value(QStringLiteral("snapshot")).toString()},
                    {QStringLiteral("time"), QDateTime::fromString(m.value(QStringLiteral("time")).toString(), Qt::ISODateWithMs)},
                    {QStringLiteral("size"), m.value(QStringLiteral("size")).toDouble()},
                    {QStringLiteral("mtime"), QDateTime::fromString(m.value(QStringLiteral("mtime")).toString(), Qt::ISODateWithMs)},
                    {QStringLiteral("dir"), m.value(QStringLiteral("type")).toString() == QLatin1String("dir")},
                });
            }
            m_drive.insert(path, {list, QDateTime::currentDateTime()});
        }
        Q_EMIT versionsChanged(url);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, path, url](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            m_fetches.remove(path);
            Q_EMIT versionsChanged(url);
        }
    });
    p->start(backupProgram(), {QStringLiteral("--versions"), path});
}

void Rewind::refreshDrive()
{
    if (m_status || !onDrive()) {
        return;
    }
    m_status = new QProcess(this);
    QProcess *p = m_status;
    connect(p, &QProcess::finished, this, [this, p](int, QProcess::ExitStatus) {
        p->deleteLater();
        QVariantList list;
        for (const QJsonValue &v : parseOutput(p).value(QStringLiteral("snapshots")).toArray()) {
            const QJsonObject s = v.toObject();
            list.append(QVariantMap{{QStringLiteral("id"), s.value(QStringLiteral("id")).toString()},
                                    {QStringLiteral("time"), QDateTime::fromString(s.value(QStringLiteral("time")).toString(), Qt::ISODateWithMs)}});
        }
        m_driveSnapshots = list;
        Q_EMIT driveChanged();
    });
    p->start(backupProgram(), {QStringLiteral("--rewind-status")});
}

QString Rewind::copyName(const QString &livePath, const QDateTime &when) const
{
    const QFileInfo info(livePath);
    const bool dir = info.isDir();
    QString base = dir ? info.fileName() : info.completeBaseName();
    QString suffix = dir || info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    if (base.isEmpty()) {
        base = info.fileName();
        suffix.clear();
    }
    // A date and time, as the copy outlives "Yesterday"; a dot in the time
    // as a colon can't be in a name on Windows drives.
    const QString stamp = QLocale().toString(when.toLocalTime(), QStringLiteral("d MMM yyyy HH.mm"));
    const QString stem = tr("%1 (%2)").arg(base, stamp);
    QString candidate = info.absolutePath() + QLatin1Char('/') + stem + suffix;
    for (int n = 2; QFileInfo::exists(candidate) || QFileInfo(candidate).isSymLink(); ++n) {
        candidate = info.absolutePath() + QLatin1Char('/') + stem + QLatin1Char(' ') + QString::number(n) + suffix;
    }
    return candidate;
}

void Rewind::materialise(const QVariantMap &version, const QString &livePath, const QString &target, Done done)
{
    if (version.value(QStringLiteral("source")).toString() == QLatin1String("pc")) {
        QString from = version.value(QStringLiteral("path")).toString();
        if (from.isEmpty()) {
            from = pcPath(version.value(QStringLiteral("snapshot")).toString(), livePath);
        }
        KJob *job = QFileInfo(from).isDir() ? static_cast<KJob *>(KIO::copyAs(QUrl::fromLocalFile(from), QUrl::fromLocalFile(target), KIO::HideProgressInfo))
                                            : static_cast<KJob *>(KIO::file_copy(QUrl::fromLocalFile(from), QUrl::fromLocalFile(target), -1, KIO::HideProgressInfo));
        connect(job, &KJob::result, this, [job, done] {
            done(job->error() == 0, job->errorString());
        });
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        const QJsonObject o = parseOutput(p);
        const bool ok = status == QProcess::NormalExit && code == 0 && o.value(QStringLiteral("state")).toString() == QLatin1String("ready");
        done(ok, ok ? QString() : driveProblem(o));
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            done(false, QCoreApplication::translate("Rewind", "Backup isn't installed."));
        }
    });
    p->start(backupProgram(), {QStringLiteral("--restore-version"), version.value(QStringLiteral("snapshot")).toString(), livePath, target});
}

void Rewind::open(const QVariantMap &version, const QUrl &live)
{
    const QString livePath = QDir::cleanPath(live.toLocalFile());
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) {
        runtime = QDir::tempPath();
    }
    // Each its own folder, so the copy keeps the file's own name.
    const QString folder = runtime + QStringLiteral("/wildos-rewind/") + QString::number(QRandomGenerator::global()->generate(), 36);
    QDir().mkpath(folder);
    const QString target = folder + QLatin1Char('/') + QFileInfo(copyName(livePath, version.value(QStringLiteral("time")).toDateTime())).fileName();
    materialise(version, livePath, target, [target](bool ok, const QString &error) {
        if (!ok) {
            Q_EMIT FileOps::instance()->failed(error.isEmpty() ? tr("That version couldn't be opened.") : error);
            return;
        }
        makeReadOnly(target);
        FileOps::instance()->open({QUrl::fromLocalFile(target)});
    });
}

void Rewind::putBackCopy(const QVariantMap &version, const QUrl &live)
{
    const QString livePath = QDir::cleanPath(live.toLocalFile());
    const QString target = copyName(livePath, version.value(QStringLiteral("time")).toDateTime());
    materialise(version, livePath, target, [target](bool ok, const QString &error) {
        if (!ok) {
            Q_EMIT FileOps::instance()->failed(error.isEmpty() ? tr("The copy couldn't be made.") : error);
            return;
        }
        const QFileInfo info(target);
        Q_EMIT FileOps::instance()->created(QUrl::fromLocalFile(info.absolutePath()), {QUrl::fromLocalFile(target)}, false);
        Q_EMIT FileOps::instance()->notice(tr("Copy made: %1").arg(info.fileName()));
    });
}

void Rewind::saveFirst(std::function<void(bool saved)> done)
{
    if (!onThisPc() || !QFileInfo::exists(saveHelper)) {
        done(false);
        return;
    }
    // The helper may be run by whoever is at the PC without a password
    // (org.wildos.rewind.save).
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            done(false);
        }
    });
    p->start(QStringLiteral("pkexec"), {saveHelper});
}

void Rewind::putBack(const QVariantMap &version, const QUrl &live)
{
    const QString livePath = QDir::cleanPath(live.toLocalFile());
    const QFileInfo now(livePath);
    if (!now.exists() && !now.isSymLink()) {
        finishPutBack(version, livePath);
        return;
    }
    saveFirst([this, version, livePath](bool saved) {
        if (saved) {
            finishPutBack(version, livePath);
            return;
        }
        // Nowhere to keep today's version as a version: the Recycle Bin
        // has it instead.
        KIO::CopyJob *job = KIO::trash({QUrl::fromLocalFile(livePath)}, KIO::HideProgressInfo);
        connect(job, &KJob::result, this, [this, job, version, livePath] {
            if (job->error()) {
                Q_EMIT FileOps::instance()->failed(tr("Today's version couldn't be kept, so nothing was put back."));
                return;
            }
            finishPutBack(version, livePath);
        });
    });
}

void Rewind::finishPutBack(const QVariantMap &version, const QString &livePath)
{
    const QFileInfo info(livePath);
    // Written beside it under a hidden name, then renamed over it, so the
    // file is never half one version and half the other.
    const QString temp = info.absolutePath() + QStringLiteral("/.") + info.fileName() + QStringLiteral(".rewind-")
        + QString::number(QRandomGenerator::global()->generate(), 36);
    const QDateTime when = version.value(QStringLiteral("time")).toDateTime();
    materialise(version, livePath, temp, [this, temp, livePath, when](bool ok, const QString &error) {
        const QFileInfo now(livePath);
        const bool replaceDir = now.isDir() && !now.isSymLink();
        if (ok && replaceDir) {
            ok = QDir(livePath).removeRecursively();
        }
        if (ok) {
            ok = std::rename(QFile::encodeName(temp).constData(), QFile::encodeName(livePath).constData()) == 0;
        }
        if (!ok) {
            QFileInfo(temp).isDir() ? (void)QDir(temp).removeRecursively() : (void)QFile::remove(temp);
            Q_EMIT FileOps::instance()->failed(error.isEmpty() ? tr("That version couldn't be put back.") : error);
            return;
        }
        Q_EMIT FileOps::instance()->notice(tr("%1 is back to how it was %2.").arg(now.fileName(), whenText(when).toLower()));
        Q_EMIT putBackDone(QUrl::fromLocalFile(livePath));
    });
}

RewindFolder::RewindFolder(QObject *parent)
    : QObject(parent)
{
    connect(Rewind::instance(), &Rewind::driveChanged, this, [this] {
        const int fromEnd = m_moments.size() - 1 - m_position;
        buildMoments();
        m_position = qMax(0, int(m_moments.size()) - 1 - fromEnd);
        Q_EMIT positionChanged();
        list();
    });
    connect(Rewind::instance(), &Rewind::putBackDone, this, [this](const QUrl &live) {
        if (live.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash) == m_folder.adjusted(QUrl::StripTrailingSlash)) {
            list();
        }
    });
}

void RewindFolder::setFolder(const QUrl &folder)
{
    if (folder == m_folder) {
        return;
    }
    m_folder = folder;
    Q_EMIT folderChanged();
    reload();
}

void RewindFolder::reload()
{
    if (!m_folder.isLocalFile()) {
        m_moments.clear();
        Q_EMIT momentsChanged();
        list();
        return;
    }
    buildMoments();
    m_position = int(m_moments.size()) - 1;
    Q_EMIT positionChanged();
    list();
    Rewind::instance()->refreshDrive();
}

void RewindFolder::buildMoments()
{
    Rewind *rewind = Rewind::instance();
    const QString path = QDir::cleanPath(m_folder.toLocalFile());
    QVariantList list;
    QDateTime oldestPc;
    const auto pc = rewind->pcSnapshots();
    for (auto it = pc.crbegin(); it != pc.crend(); ++it) {
        const QString copy = rewind->pcPath(it->first, path);
        if (!copy.isEmpty() && QFileInfo(copy).isDir()) {
            list.append(QVariantMap{{QStringLiteral("source"), QStringLiteral("pc")}, {QStringLiteral("snapshot"), it->first}, {QStringLiteral("time"), it->second}});
            if (!oldestPc.isValid() || it->second < oldestPc) {
                oldestPc = it->second;
            }
        }
    }
    // The drive reaches back further; nearer than this PC's oldest version,
    // this PC's own say the same and open at once.
    QVariantList older;
    for (const QVariant &v : rewind->driveSnapshots()) {
        const QVariantMap s = v.toMap();
        const QDateTime time = s.value(QStringLiteral("time")).toDateTime();
        if (!oldestPc.isValid() || time < oldestPc) {
            older.append(QVariantMap{{QStringLiteral("source"), QStringLiteral("drive")}, {QStringLiteral("snapshot"), s.value(QStringLiteral("id"))}, {QStringLiteral("time"), time}});
        }
    }
    list = older + list;
    list.append(QVariantMap{{QStringLiteral("source"), QStringLiteral("now")}, {QStringLiteral("time"), QDateTime::currentDateTime()}});
    QString previous;
    for (QVariant &v : list) {
        QVariantMap m = v.toMap();
        const QString label = m.value(QStringLiteral("source")) == QLatin1String("now") ? rewind->whenText(QDateTime::currentDateTime())
                                                                                        : rewind->whenText(m.value(QStringLiteral("time")).toDateTime());
        m.insert(QStringLiteral("label"), label);
        // The slider names a stop only where the words change.
        m.insert(QStringLiteral("tick"), label == previous ? QString() : label);
        previous = label;
        v = m;
    }
    m_moments = list;
    Q_EMIT momentsChanged();
}

void RewindFolder::setPosition(int position)
{
    position = qBound(0, position, int(m_moments.size()) - 1);
    if (position == m_position) {
        return;
    }
    m_position = position;
    Q_EMIT positionChanged();
    list();
}

QVariantMap RewindFolder::entry(const QString &name, bool dir, double size, const QDateTime &mtime, const QString &url) const
{
    static QMimeDatabase mimes;
    const QString livePath = QDir::cleanPath(m_folder.toLocalFile()) + QLatin1Char('/') + name;
    const QFileInfo live(livePath);
    QString status = QStringLiteral("same");
    if (!live.exists() && !live.isSymLink()) {
        status = QStringLiteral("deleted");
    } else if (!dir && !sameFile(live, size, mtime)) {
        status = QStringLiteral("different");
    }
    const QString icon = dir ? QStringLiteral("folder") : mimes.mimeTypeForFile(name, QMimeDatabase::MatchExtension).iconName();
    return {
        {QStringLiteral("name"), name},
        {QStringLiteral("shownName"), Format::visibleName(name, dir, Settings::instance()->showExtensions())},
        {QStringLiteral("dir"), dir},
        {QStringLiteral("size"), size},
        {QStringLiteral("sizeText"), dir ? QString() : Format::size(qint64(size))},
        {QStringLiteral("mtime"), mtime},
        {QStringLiteral("dateText"), Format::date(mtime)},
        {QStringLiteral("icon"), icon},
        {QStringLiteral("status"), status},
        {QStringLiteral("url"), url},
    };
}

void RewindFolder::setEntries(QVariantList entries, const QString &problem)
{
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(entries.begin(), entries.end(), [&collator](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap();
        const QVariantMap y = b.toMap();
        if (x.value(QStringLiteral("dir")).toBool() != y.value(QStringLiteral("dir")).toBool()) {
            return x.value(QStringLiteral("dir")).toBool();
        }
        return collator.compare(x.value(QStringLiteral("shownName")).toString(), y.value(QStringLiteral("shownName")).toString()) < 0;
    });
    m_entries = entries;
    m_problem = problem;
    m_listing = false;
    Q_EMIT entriesChanged();
}

void RewindFolder::list()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
    }
    if (!m_folder.isLocalFile()) {
        setEntries({}, QString());
        return;
    }
    const QVariantMap moment = m_moments.value(m_position).toMap();
    const QString source = moment.value(QStringLiteral("source")).toString();
    const QString path = QDir::cleanPath(m_folder.toLocalFile());
    const bool hidden = Settings::instance()->showHidden();
    if (source != QLatin1String("drive")) {
        const QString dir = source == QLatin1String("pc") ? Rewind::instance()->pcPath(moment.value(QStringLiteral("snapshot")).toString(), path) : path;
        QVariantList entries;
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
        if (hidden) {
            filters |= QDir::Hidden;
        }
        for (const QFileInfo &info : QDir(dir).entryInfoList(filters)) {
            entries.append(entry(info.fileName(), info.isDir(), double(info.size()), info.lastModified(), QUrl::fromLocalFile(info.absoluteFilePath()).toString()));
        }
        setEntries(entries, QString());
        return;
    }
    m_listing = true;
    m_entries.clear();
    m_problem.clear();
    Q_EMIT entriesChanged();
    m_process = new QProcess(this);
    QProcess *p = m_process;
    connect(p, &QProcess::finished, this, [this, p, hidden](int, QProcess::ExitStatus) {
        p->deleteLater();
        const QJsonObject o = parseOutput(p);
        if (o.value(QStringLiteral("state")).toString() != QLatin1String("ready")) {
            setEntries({}, driveProblem(o));
            return;
        }
        QVariantList entries;
        for (const QJsonValue &v : o.value(QStringLiteral("entries")).toArray()) {
            const QJsonObject e = v.toObject();
            const QString name = e.value(QStringLiteral("name")).toString();
            if (!hidden && name.startsWith(QLatin1Char('.'))) {
                continue;
            }
            entries.append(entry(name, e.value(QStringLiteral("type")).toString() == QLatin1String("dir"), e.value(QStringLiteral("size")).toDouble(),
                                 QDateTime::fromString(e.value(QStringLiteral("mtime")).toString(), Qt::ISODateWithMs), QString()));
        }
        setEntries(entries, entries.isEmpty() ? tr("This folder wasn't in that backup.") : QString());
    });
    p->start(QStandardPaths::findExecutable(QStringLiteral("wildos-backup")),
             {QStringLiteral("--list-folder"), moment.value(QStringLiteral("snapshot")).toString(), path});
}

QVariantMap RewindFolder::version(int row) const
{
    const QVariantMap moment = m_moments.value(m_position).toMap();
    const QVariantMap e = m_entries.value(row).toMap();
    return {
        {QStringLiteral("source"), moment.value(QStringLiteral("source"))},
        {QStringLiteral("snapshot"), moment.value(QStringLiteral("snapshot"))},
        {QStringLiteral("time"), moment.value(QStringLiteral("time"))},
        {QStringLiteral("label"), moment.value(QStringLiteral("label"))},
        {QStringLiteral("dir"), e.value(QStringLiteral("dir"))},
        {QStringLiteral("path"), moment.value(QStringLiteral("source")) == QLatin1String("pc") ? QUrl(e.value(QStringLiteral("url")).toString()).toLocalFile() : QString()},
    };
}

QUrl RewindFolder::liveUrl(int row) const
{
    return QUrl::fromLocalFile(QDir::cleanPath(m_folder.toLocalFile()) + QLatin1Char('/') + m_entries.value(row).toMap().value(QStringLiteral("name")).toString());
}
