#include "rewindcli.h"

#include "drives.h"
#include "keyring.h"
#include "paths.h"
#include "plan.h"
#include "restic.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
const char *const commands[] = {"--rewind-status", "--versions", "--list-folder", "--restore-version"};

// The backups as last listed, for Settings while the drive is unplugged.
QString snapshotCache()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/wildos-backup/snapshots.json");
}

int print(QJsonObject out)
{
    if (!out.contains(QStringLiteral("state"))) {
        out.insert(QStringLiteral("state"), QStringLiteral("ready"));
    }
    const QByteArray text = QJsonDocument(out).toJson(QJsonDocument::Compact);
    std::fwrite(text.constData(), 1, size_t(text.size()), stdout);
    std::fputc('\n', stdout);
    return 0;
}

QJsonObject problem(const QString &state, const QString &error = {})
{
    QJsonObject o{{QStringLiteral("state"), state}};
    if (!error.isEmpty()) {
        o.insert(QStringLiteral("error"), error);
    }
    return o;
}

QDateTime lastBackup()
{
    QDateTime newest;
    for (const QJsonValue &d : Settings::instance()->driveList()) {
        const QDateTime when = QDateTime::fromString(d.toObject().value(QStringLiteral("lastBackup")).toString(), Qt::ISODate);
        if (when.isValid() && (!newest.isValid() || when > newest)) {
            newest = when;
        }
    }
    return newest;
}

// The person's drive that is plugged in, the default first.
DriveInfo pluggedDrive()
{
    Settings *settings = Settings::instance();
    QStringList order{settings->defaultDrive()};
    for (const QJsonValue &v : settings->driveList()) {
        const QString uuid = v.toObject().value(QStringLiteral("uuid")).toString();
        if (!order.contains(uuid)) {
            order.append(uuid);
        }
    }
    const QList<DriveInfo> present = Drives::scan();
    for (const QString &uuid : std::as_const(order)) {
        for (const DriveInfo &d : present) {
            if (!uuid.isEmpty() && d.uuid == uuid) {
                return d;
            }
        }
    }
    return {};
}

struct Repo {
    QString path;
    QByteArray password;
    QString driveName;
    QString mountPoint;
};

// Opens the repository without asking anything; an empty QJsonObject
// when it is ready, else the problem to print.
QJsonObject open(Repo *repo)
{
    Settings *settings = Settings::instance();
    if (!settings->configured()) {
        return problem(QStringLiteral("notSetUp"));
    }
    const DriveInfo drive = pluggedDrive();
    if (drive.uuid.isEmpty()) {
        return problem(QStringLiteral("noDrive"));
    }
    repo->driveName = settings->drive(drive.uuid).value(QStringLiteral("name")).toString();
    QString why;
    repo->mountPoint = Drives::mount(drive, false, &why);
    if (repo->mountPoint.isEmpty()) {
        return problem(QStringLiteral("noDrive"), why);
    }
    repo->path = repo->mountPoint + QLatin1Char('/') + Paths::repoFolder();
    if (!QFileInfo::exists(repo->path + QStringLiteral("/config"))) {
        return problem(QStringLiteral("noBackups"));
    }
    // The test rig's folder for a drive (Drives::scan) has no keyring
    // beside it either.
    const QByteArray testPassword = qgetenv("WILDOS_BACKUP_TEST_PASSWORD");
    if (drive.uuid == QLatin1String("test-drive") && !testPassword.isEmpty()) {
        repo->password = testPassword;
    } else if (!Keyring::readBlocking(&repo->password, &why)) {
        return problem(QStringLiteral("needPassword"));
    }
    return {};
}

// One restic command, waited for. Reading goes without a lock, so a
// backup running at the same time never makes Files wait.
int restic(const Repo &repo, QStringList args, QByteArray *output, QString *error, bool lock = false)
{
    Restic r(repo.path, repo.password);
    r.setCollect(true);
    QEventLoop loop;
    int code = Restic::NotStarted;
    QObject::connect(&r, &Restic::finished, &loop, [&](int c) {
        code = c;
        loop.quit();
    });
    if (!lock) {
        args.prepend(QStringLiteral("--no-lock"));
    }
    r.start(args);
    loop.exec();
    if (output) {
        *output = r.output();
    }
    if (error) {
        *error = r.errorText();
    }
    return code;
}

QJsonObject failure(int code, const QString &error)
{
    if (code == Restic::Locked) {
        return problem(QStringLiteral("locked"), Restic::explain(code, error));
    }
    if (code == Restic::WrongPassword) {
        return problem(QStringLiteral("needPassword"), Restic::explain(code, error));
    }
    return problem(QStringLiteral("failed"), Restic::explain(code, error));
}

QJsonArray readCache()
{
    QFile f(snapshotCache());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
}

// [{ id, time }] oldest first, as restic lists them; written to the cache.
bool listSnapshots(const Repo &repo, QJsonArray *list, QJsonObject *fail)
{
    QByteArray out;
    QString error;
    const int code = restic(repo, {QStringLiteral("snapshots"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("wildos-files")}, &out, &error);
    if (code != Restic::Ok) {
        *fail = failure(code, error);
        return false;
    }
    for (const QJsonValue &v : QJsonDocument::fromJson(out).array()) {
        const QJsonObject s = v.toObject();
        list->append(QJsonObject{{QStringLiteral("id"), s.value(QStringLiteral("id"))}, {QStringLiteral("time"), s.value(QStringLiteral("time"))}});
    }
    QDir().mkpath(QFileInfo(snapshotCache()).absolutePath());
    QSaveFile cache(snapshotCache());
    if (cache.open(QIODevice::WriteOnly)) {
        cache.write(QJsonDocument(*list).toJson(QJsonDocument::Compact));
        cache.commit();
    }
    return true;
}

QJsonObject node(const QJsonObject &n)
{
    return {
        {QStringLiteral("name"), n.value(QStringLiteral("name"))},
        {QStringLiteral("type"), n.value(QStringLiteral("type"))},
        {QStringLiteral("size"), n.value(QStringLiteral("size")).toDouble()},
        {QStringLiteral("mtime"), n.value(QStringLiteral("mtime"))},
    };
}

int status()
{
    QJsonObject out;
    const QDateTime last = lastBackup();
    if (last.isValid()) {
        out.insert(QStringLiteral("lastBackup"), last.toString(Qt::ISODate));
    }
    Repo repo;
    const QJsonObject fail = open(&repo);
    QJsonArray list;
    QJsonObject listFail;
    if (fail.isEmpty() && listSnapshots(repo, &list, &listFail)) {
        out.insert(QStringLiteral("cached"), false);
    } else {
        list = readCache();
        out.insert(QStringLiteral("cached"), true);
        const QJsonObject why = fail.isEmpty() ? listFail : fail;
        for (auto it = why.constBegin(); it != why.constEnd(); ++it) {
            out.insert(it.key(), it.value());
        }
    }
    if (!repo.mountPoint.isEmpty()) {
        const QStorageInfo info(repo.mountPoint);
        out.insert(QStringLiteral("driveTotal"), double(info.bytesTotal()));
        out.insert(QStringLiteral("driveUsed"), double(info.bytesTotal() - info.bytesAvailable()));
    }
    out.insert(QStringLiteral("driveName"), repo.driveName);
    out.insert(QStringLiteral("snapshots"), list);
    return print(out);
}

int versions(const QString &path)
{
    Repo repo;
    const QJsonObject fail = open(&repo);
    if (!fail.isEmpty()) {
        return print(fail);
    }
    QJsonArray list;
    QJsonObject listFail;
    if (!listSnapshots(repo, &list, &listFail)) {
        return print(listFail);
    }
    QHash<QString, QString> times;
    for (const QJsonValue &v : std::as_const(list)) {
        times.insert(v[QStringLiteral("id")].toString(), v[QStringLiteral("time")].toString());
    }
    QByteArray found;
    QString error;
    const int code = restic(repo, {QStringLiteral("find"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("wildos-files"),
                                   QStringLiteral("--"), Plan::escape(path)},
                            &found, &error);
    if (code != Restic::Ok) {
        return print(failure(code, error));
    }
    QList<QJsonObject> hits;
    for (const QJsonValue &r : QJsonDocument::fromJson(found).array()) {
        const QString snapshot = r[QStringLiteral("snapshot")].toString();
        // A folder's pattern finds what is inside it too.
        for (const QJsonValue &m : r[QStringLiteral("matches")].toArray()) {
            if (m[QStringLiteral("path")].toString() != path) {
                continue;
            }
            hits.append(QJsonObject{
                {QStringLiteral("snapshot"), snapshot},
                {QStringLiteral("time"), times.value(snapshot)},
                {QStringLiteral("type"), m[QStringLiteral("type")]},
                {QStringLiteral("size"), m[QStringLiteral("size")].toDouble()},
                {QStringLiteral("mtime"), m[QStringLiteral("mtime")]},
            });
        }
    }
    std::sort(hits.begin(), hits.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(QStringLiteral("time")).toString() < b.value(QStringLiteral("time")).toString();
    });
    QJsonArray out;
    for (const QJsonObject &o : std::as_const(hits)) {
        out.append(o);
    }
    return print({{QStringLiteral("versions"), out}});
}

int listFolder(const QString &snapshot, const QString &path)
{
    Repo repo;
    const QJsonObject fail = open(&repo);
    if (!fail.isEmpty()) {
        return print(fail);
    }
    QByteArray found;
    QString error;
    const int code = restic(repo, {QStringLiteral("ls"), QStringLiteral("--json"), snapshot, path}, &found, &error);
    if (code != Restic::Ok) {
        return print(failure(code, error));
    }
    QJsonArray entries;
    for (const QByteArray &line : found.split('\n')) {
        const QJsonObject n = QJsonDocument::fromJson(line).object();
        const QString p = n.value(QStringLiteral("path")).toString();
        if (n.value(QStringLiteral("struct_type")).toString() == QLatin1String("node") && p != path
            && p.left(p.lastIndexOf(QLatin1Char('/'))) == path) {
            entries.append(node(n));
        }
    }
    return print({{QStringLiteral("entries"), entries}});
}

int restoreVersion(const QString &snapshot, const QString &path, const QString &target)
{
    const QFileInfo to(target);
    if (to.exists() || to.isSymLink()) {
        print(problem(QStringLiteral("failed"), QCoreApplication::translate("RewindCli", "There is already something called %1 there.").arg(to.fileName())));
        return 1;
    }
    Repo repo;
    const QJsonObject fail = open(&repo);
    if (!fail.isEmpty()) {
        print(fail);
        return 1;
    }
    // Hidden, beside where it goes, so putting it in place is a rename.
    const QString stage = to.absolutePath() + QStringLiteral("/.wildos-rewind-") + QString::number(QRandomGenerator::global()->generate(), 36);
    if (!QDir().mkpath(stage)) {
        print(problem(QStringLiteral("failed"), QCoreApplication::translate("RewindCli", "Couldn't write to %1.").arg(to.absolutePath())));
        return 1;
    }
    QString error;
    const int code = restic(repo, {QStringLiteral("restore"), snapshot, QStringLiteral("--target"), stage, QStringLiteral("--include"), Plan::escape(path)},
                            nullptr, &error, true);
    const bool moved = code == Restic::Ok && QDir().rename(stage + path, target);
    QDir(stage).removeRecursively();
    if (code != Restic::Ok) {
        print(failure(code, error));
        return 1;
    }
    if (!moved) {
        print(problem(QStringLiteral("failed"), QCoreApplication::translate("RewindCli", "%1 isn't in that backup.").arg(QFileInfo(path).fileName())));
        return 1;
    }
    return print({});
}
}

namespace RewindCli
{
bool wanted(int argc, char *argv[])
{
    if (argc < 2) {
        return false;
    }
    for (const char *c : commands) {
        if (std::strcmp(argv[1], c) == 0) {
            return true;
        }
    }
    return false;
}

int run(int argc, char *argv[])
{
    // No display needed, and nothing to show: the keyring and UDisks2 are
    // reached over D-Bus.
    QCoreApplication app(argc, argv);
    app.setOrganizationDomain(QStringLiteral("wildos.org"));
    app.setOrganizationName(QStringLiteral("wildos"));
    app.setApplicationName(QStringLiteral("backup"));
    const QStringList args = app.arguments().mid(1);
    const QString cmd = args.value(0);
    auto cleanPath = [](const QString &p) {
        return QDir::cleanPath(QFileInfo(p).absoluteFilePath());
    };
    if (cmd == QLatin1String("--rewind-status") && args.size() == 1) {
        return status();
    }
    if (cmd == QLatin1String("--versions") && args.size() == 2) {
        return versions(cleanPath(args.at(1)));
    }
    if (cmd == QLatin1String("--list-folder") && args.size() == 3) {
        return listFolder(args.at(1), cleanPath(args.at(2)));
    }
    if (cmd == QLatin1String("--restore-version") && args.size() == 4) {
        return restoreVersion(args.at(1), cleanPath(args.at(2)), cleanPath(args.at(3)));
    }
    std::fputs("usage: wildos-backup --rewind-status | --versions PATH | --list-folder SNAPSHOT PATH"
               " | --restore-version SNAPSHOT PATH TARGET\n",
               stderr);
    return 2;
}
}
