#include "aptwatch.h"
#include "appinfo.h"
#include "procinfo.h"
#include "service.h"
#include "text.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>

namespace
{
const QString partialDir = QStringLiteral("/var/cache/apt/archives/partial");
const QString archivesDir = QStringLiteral("/var/cache/apt/archives");
const QString dpkgLog = QStringLiteral("/var/log/dpkg.log");
const QString termLog = QStringLiteral("/var/log/apt/term.log");
const QString listDir = QStringLiteral("/run/wildos-installs");

// Runs that are updates, not installs: the automatic security updates and
// Loomra OS's own background updates.
const QStringList updaters = {QStringLiteral("unattended-upgr"), QStringLiteral("apt.systemd.dai"), QStringLiteral("updates-backgro")};
const QStringList aptFrontends = {QStringLiteral("apt"), QStringLiteral("apt-get"), QStringLiteral("aptitude"), QStringLiteral("nala")};

QByteArray readFrom(const QString &path, qint64 &pos)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    // A rotated log starts again from the top.
    if (f.size() < pos) {
        pos = 0;
    }
    if (!f.seek(pos)) {
        return {};
    }
    const QByteArray data = f.read(4 << 20);
    pos += data.size();
    return data;
}
}

AptWatch::AptWatch(Service *service, QObject *parent)
    : QObject(parent)
    , m_service(service)
{
    QProcess arch;
    arch.start(QStringLiteral("dpkg"), {QStringLiteral("--print-architecture")});
    if (arch.waitForFinished(2000)) {
        m_arch = QString::fromUtf8(arch.readAllStandardOutput()).trimmed();
    }

    m_poll.setInterval(250);
    connect(&m_poll, &QTimer::timeout, this, &AptWatch::poll);

    if (QFileInfo(partialDir).isDir()) {
        m_partial.addPath(partialDir);
    }
    connect(&m_partial, &QFileSystemWatcher::directoryChanged, this, &AptWatch::scanDownloads);

    // Lists the hook left for runs that are over (the service was not
    // there to take them).
    const QFileInfoList lists = QDir(listDir).entryInfoList({QStringLiteral("apt-*.list")}, QDir::Files);
    for (const QFileInfo &f : lists) {
        const uint pid = f.fileName().section(QLatin1Char('-'), 1, 1).toUInt();
        if (!Proc::alive(pid)) {
            QFile::remove(f.filePath());
        }
    }
    QTimer::singleShot(0, this, &AptWatch::scanDownloads);
}

QString AptWatch::key(const QString &package) const
{
    const int colon = package.indexOf(QLatin1Char(':'));
    if (colon < 0) {
        return package;
    }
    const QString arch = package.mid(colon + 1);
    if (arch == m_arch || arch == QLatin1String("all")) {
        return package.left(colon);
    }
    return package;
}

QStringList AptWatch::requestedPackages(const QStringList &argv, bool *isInstall)
{
    // "bash -c 'sudo apt install -y steam'" arrives as one word.
    QStringList words;
    for (const QString &a : argv) {
        if (a.contains(QLatin1Char(' '))) {
            words += QProcess::splitCommand(a);
        } else {
            words += a;
        }
    }
    QStringList packages;
    bool install = false;
    bool afterApt = false;
    bool inPackages = false;
    for (const QString &w : std::as_const(words)) {
        const QString base = QFileInfo(w).fileName();
        if (!afterApt) {
            afterApt = aptFrontends.contains(base) || base == QLatin1String("pkcon") || base == QLatin1String("dpkg");
            if (base == QLatin1String("dpkg")) {
                inPackages = true;
                install = true;
            }
            continue;
        }
        if (w == QLatin1String("&&") || w == QLatin1String(";") || w == QLatin1String("||")) {
            break;
        }
        if (!inPackages) {
            if (w == QLatin1String("install") || w == QLatin1String("reinstall")) {
                install = true;
                inPackages = true;
            } else if (!w.startsWith(QLatin1Char('-'))) {
                // Another action (upgrade, remove, update).
                break;
            }
            continue;
        }
        if (w.startsWith(QLatin1Char('-'))) {
            continue;
        }
        QString name = w;
        if (name.endsWith(QLatin1String(".deb"))) {
            name = QFileInfo(name).fileName().section(QLatin1Char('_'), 0, 0);
        } else {
            name = name.section(QLatin1Char('='), 0, 0).section(QLatin1Char('/'), 0, 0);
        }
        if (!name.isEmpty()) {
            packages.append(name);
        }
    }
    if (isInstall) {
        *isInstall = install;
    }
    return packages;
}

AptWatch::Mode AptWatch::classify(uint pid, Job **job) const
{
    *job = nullptr;
    const QList<Proc::Entry> chain = Proc::ancestry(pid);
    for (const Proc::Entry &e : chain) {
        if (updaters.contains(e.comm)) {
            return Mode::Ignore;
        }
        if (e.comm == QLatin1String("packagekitd")) {
            for (Job *j : m_service->jobs()) {
                if (!j->finished && j->source() == QLatin1String("packagekit") && j->state() != QLatin1String("queued")) {
                    *job = j;
                    return Mode::PackageKit;
                }
            }
            return Mode::Ignore;
        }
    }
    if (Job *j = m_service->jobForProcess(pid)) {
        *job = j;
        return j->relay.isEmpty() ? Mode::Helper : Mode::Relay;
    }
    return Mode::Own;
}

void AptWatch::nameJob(Job *job, const QStringList &packages)
{
    if (!job || packages.isEmpty()) {
        return;
    }
    const AppInfo info = AppInfoLookup::instance()->best(packages);
    if (info.isApp()) {
        m_service->change(job, {{QStringLiteral("app"), info.name},
                                {QStringLiteral("icon"), info.icon.isEmpty() ? QStringLiteral("package-x-generic") : info.icon},
                                {QStringLiteral("desktopId"), info.desktopId}});
        return;
    }
    const QString first = AppInfoLookup::mainPackage(packages);
    m_service->change(job, {{QStringLiteral("app"), AppInfoLookup::bareName(first)}, {QStringLiteral("icon"), QStringLiteral("package-x-generic")}});
    const QString id = job->id;
    AppInfoLookup::instance()->describe(first, this, [this, id, first](const QString &summary) {
        Job *j = m_service->job(id);
        if (j && j->app() == AppInfoLookup::bareName(first)) {
            m_service->change(j, {{QStringLiteral("app"), summary}});
        }
    });
}

void AptWatch::fetchDownloadSize(uint pid, const QStringList &requested)
{
    if (requested.isEmpty()) {
        return;
    }
    // What apt is about to fetch, worked out again without taking apt's
    // lock or downloading anything.
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process, pid] {
        quint64 total = 0;
        const QList<QByteArray> lines = process->readAllStandardOutput().split('\n');
        for (const QByteArray &line : lines) {
            if (!line.startsWith('\'')) {
                continue;
            }
            const QList<QByteArray> fields = line.split(' ');
            if (fields.size() >= 3) {
                total += fields.at(2).toULongLong();
            }
        }
        process->deleteLater();
        auto it = m_runs.find(pid);
        if (it == m_runs.end() || it->dpkgSeen || total == 0) {
            return;
        }
        // Files already complete when this ran are not in its list.
        it->totalBytes = total + it->bytes;
    });
    QStringList args = {QStringLiteral("-qq"), QStringLiteral("--print-uris"), QStringLiteral("-o"), QStringLiteral("Debug::NoLocking=1"), QStringLiteral("install")};
    process->setStandardInputFile(QProcess::nullDevice());
    process->start(QStringLiteral("apt-get"), args + requested);
}

void AptWatch::scanDownloads()
{
    m_service->poke();
    // apt between downloads (asking, or already unpacking) is left to its
    // hook.
    if (QDir(partialDir).entryList(QDir::Files).isEmpty()) {
        return;
    }
    for (uint pid : Proc::find(aptFrontends)) {
        if (m_runs.contains(pid) || m_ignored.contains(pid)) {
            continue;
        }
        bool install = false;
        const QStringList requested = requestedPackages(Proc::cmdline(pid), &install);
        Job *job = nullptr;
        const Mode mode = install ? classify(pid, &job) : Mode::Ignore;
        if (mode == Mode::Ignore || mode == Mode::PackageKit) {
            m_ignored.insert(pid);
            continue;
        }
        Run run;
        run.pid = pid;
        run.mode = mode;
        run.requested = requested;
        run.startedSecs = QDateTime::currentSecsSinceEpoch();
        run.tick.start();
        if (mode == Mode::Own) {
            job = m_service->create({{QStringLiteral("state"), QStringLiteral("downloading")}, {QStringLiteral("source"), QStringLiteral("apt")}},
                                    Proc::ownerOf(pid));
            nameJob(job, requested);
        }
        run.jobId = job->id;
        m_runs.insert(pid, run);
        fetchDownloadSize(pid, requested);
    }
    if (!m_runs.isEmpty() && !m_poll.isActive()) {
        m_poll.start();
    }
}

void AptWatch::aptRun(uint pid, const QString &listFile, quint64 dpkgPos, quint64 termPos)
{
    m_service->poke();
    // Only the hook's own lists, never a path someone else chose.
    if (!listFile.startsWith(listDir + QLatin1Char('/')) || listFile.contains(QLatin1String(".."))) {
        return;
    }
    QFile f(listFile);
    QStringList debs, configure, removes, fresh;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // Version 2: "name old-version direction new-version action", the
        // action being the .deb to unpack, **CONFIGURE** or **REMOVE**.
        while (!f.atEnd()) {
            const QList<QByteArray> fields = f.readLine().trimmed().split(' ');
            if (fields.size() < 5) {
                continue;
            }
            const QString name = key(QString::fromUtf8(fields.at(0)));
            const QByteArray action = fields.last();
            if (action == "**CONFIGURE**") {
                configure.append(name);
            } else if (action == "**REMOVE**") {
                removes.append(name);
            } else if (action.endsWith(".deb")) {
                debs.append(name);
                if (fields.at(1) == "-") {
                    fresh.append(name);
                }
            }
        }
        f.close();
    }
    QFile::remove(listFile);
    if (m_ignored.contains(pid)) {
        return;
    }

    auto it = m_runs.find(pid);
    if (it == m_runs.end()) {
        Job *job = nullptr;
        Mode mode = classify(pid, &job);
        bool install = false;
        const QStringList requested = requestedPackages(Proc::cmdline(pid), &install);
        // A run that only updates or removes is not an install, unless
        // it is part of one (PackageKit, a terminal, a helper).
        if (mode == Mode::Own && fresh.isEmpty() && !install) {
            mode = Mode::Ignore;
        }
        if (mode == Mode::Ignore) {
            m_ignored.insert(pid);
            return;
        }
        Run run;
        run.pid = pid;
        run.mode = mode;
        run.requested = requested;
        run.startedSecs = QDateTime::currentSecsSinceEpoch();
        run.tick.start();
        if (mode == Mode::Own) {
            job = m_service->create({{QStringLiteral("state"), QStringLiteral("installing")}, {QStringLiteral("source"), QStringLiteral("apt")}},
                                    Proc::ownerOf(pid));
            nameJob(job, requested + fresh);
        } else if (mode == Mode::Relay && job->props.value(QStringLiteral("desktopId")).toString().isEmpty()) {
            const AppInfo info = AppInfoLookup::instance()->best(requested + fresh);
            if (info.isApp()) {
                m_service->change(job, {{QStringLiteral("app"), info.name}, {QStringLiteral("icon"), info.icon}, {QStringLiteral("desktopId"), info.desktopId}});
            }
        }
        run.jobId = job->id;
        it = m_runs.insert(pid, run);
    }
    Run &run = *it;
    run.debs += debs;
    // A package unpacked in this run is listed again to be configured: it
    // counts once.
    for (const QString &p : std::as_const(configure)) {
        if (!run.debs.contains(p) && !run.configureOnly.contains(p)) {
            run.configureOnly.append(p);
        }
    }
    run.removes += removes;
    for (const QString &p : std::as_const(fresh)) {
        run.fresh.insert(p);
    }
    // Found by its download with nothing named on its command line
    // ("apt-get -f install"): named now from what it installs.
    if (run.mode == Mode::Own) {
        if (Job *job = m_service->job(run.jobId); job && job->app().isEmpty()) {
            nameJob(job, fresh.isEmpty() ? debs : fresh);
        }
    }
    if (run.dpkgPos < 0) {
        run.dpkgPos = qint64(dpkgPos);
        run.termPos = qint64(termPos);
    }
    report(run);
    if (!m_poll.isActive()) {
        m_poll.start();
    }
}

void AptWatch::dpkgRun(uint pid, quint64 dpkgPos)
{
    m_service->poke();
    if (m_runs.contains(pid) || m_ignored.contains(pid)) {
        return;
    }
    const QStringList argv = Proc::cmdline(pid);
    const QString cwd = QFileInfo(QStringLiteral("/proc/%1/cwd").arg(pid)).symLinkTarget();
    QStringList debs, fresh;
    for (const QString &a : argv.mid(1)) {
        if (!a.endsWith(QLatin1String(".deb"))) {
            continue;
        }
        const QString path = QFileInfo(a).isAbsolute() ? a : cwd + QLatin1Char('/') + a;
        QProcess field;
        field.start(QStringLiteral("dpkg-deb"), {QStringLiteral("-f"), path, QStringLiteral("Package")});
        if (!field.waitForFinished(2000)) {
            continue;
        }
        const QString name = QString::fromUtf8(field.readAllStandardOutput()).trimmed();
        if (name.isEmpty()) {
            continue;
        }
        debs.append(name);
        if (QDir(QStringLiteral("/var/lib/dpkg/info")).entryList({name + QStringLiteral(".list"), name + QStringLiteral(":*.list")}).isEmpty()) {
            fresh.append(name);
        }
    }
    Job *job = nullptr;
    const Mode mode = debs.isEmpty() ? Mode::Ignore : classify(pid, &job);
    if (mode == Mode::Ignore || mode == Mode::PackageKit) {
        m_ignored.insert(pid);
        return;
    }
    Run run;
    run.pid = pid;
    run.mode = mode;
    run.debs = debs;
    run.requested = debs;
    for (const QString &p : std::as_const(fresh)) {
        run.fresh.insert(p);
    }
    run.dpkgPos = qint64(dpkgPos);
    run.startedSecs = QDateTime::currentSecsSinceEpoch();
    run.tick.start();
    if (mode == Mode::Own) {
        job = m_service->create({{QStringLiteral("state"), QStringLiteral("installing")}, {QStringLiteral("source"), QStringLiteral("apt")}},
                                Proc::ownerOf(pid));
        nameJob(job, debs);
    }
    run.jobId = job->id;
    m_runs.insert(pid, run);
    report(m_runs[pid]);
    if (!m_poll.isActive()) {
        m_poll.start();
    }
}

void AptWatch::handleDpkgLine(Run &run, const QByteArray &raw)
{
    // "2026-12-04 10:00:00 status installed steam-installer:amd64 1:1.0"
    const QList<QByteArray> t = raw.simplified().split(' ');
    if (t.size() < 4) {
        return;
    }
    const QByteArray action = t.at(2);
    const bool dpkgOnly = run.termPos < 0 && run.mode == Mode::Own;
    Job *job = m_service->job(run.jobId);
    if (action == "status" && t.size() >= 5) {
        const QString package = key(QString::fromUtf8(t.at(4)));
        const QByteArray state = t.at(3);
        if (state == "unpacked") {
            run.unpacked.insert(package);
        } else if (state == "installed") {
            run.installed.insert(package);
        } else if (state == "not-installed" || state == "config-files") {
            run.removed.insert(package);
        }
        run.dpkgSeen = true;
    } else if (action == "install" || action == "upgrade" || action == "configure" || action == "remove" || action == "purge") {
        run.current = key(QString::fromUtf8(t.at(3)));
        run.currentAction = action == "install" || action == "upgrade" ? QStringLiteral("unpack") : action == "configure" ? QStringLiteral("configure") : QStringLiteral("remove");
        run.dpkgSeen = true;
        // dpkg run by hand writes nothing to apt's terminal log: its own
        // log gives the Details something to show.
        if (dpkgOnly && job) {
            const QString bare = AppInfoLookup::bareName(run.current);
            const QString line = run.currentAction == QLatin1String("unpack")      ? Text::tr("Unpacking %1").arg(bare)
                                 : run.currentAction == QLatin1String("configure") ? Text::tr("Setting up %1").arg(bare)
                                                                                    : Text::tr("Removing %1").arg(bare);
            m_service->appendLog(job, line + QLatin1Char('\n'));
        }
    }
}

void AptWatch::readLogs(Run &run)
{
    if (run.dpkgPos >= 0) {
        run.dpkgRest += readFrom(dpkgLog, run.dpkgPos);
        int nl;
        while ((nl = run.dpkgRest.indexOf('\n')) >= 0) {
            handleDpkgLine(run, run.dpkgRest.left(nl));
            run.dpkgRest.remove(0, nl + 1);
        }
    }
    if (run.termPos >= 0 && (run.mode == Mode::Own || run.mode == Mode::PackageKit || run.mode == Mode::Helper)) {
        const QByteArray data = readFrom(termLog, run.termPos);
        if (!data.isEmpty()) {
            // Whole UTF-8 characters only; the rest waits for the next read.
            QByteArray text = run.termRest + data;
            int cut = text.size();
            for (int i = text.size() - 1; i >= 0 && i >= text.size() - 4; --i) {
                const uchar c = uchar(text.at(i));
                if ((c & 0xC0) == 0x80) {
                    continue;
                }
                if (c >= 0xC0) {
                    const int need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
                    if (text.size() - i < need) {
                        cut = i;
                    }
                }
                break;
            }
            run.termRest = text.mid(cut);
            if (Job *job = m_service->job(run.jobId)) {
                m_service->appendLog(job, QString::fromUtf8(text.left(cut)));
            }
        }
    }
}

void AptWatch::measureDownload(Run &run)
{
    if (run.tick.elapsed() < 1000 && run.bytes > 0) {
        return;
    }
    quint64 bytes = 0;
    for (const QFileInfo &f : QDir(partialDir).entryInfoList(QDir::Files)) {
        bytes += f.size();
    }
    for (const QFileInfo &f : QDir(archivesDir).entryInfoList({QStringLiteral("*.deb")}, QDir::Files)) {
        if (f.lastModified().toSecsSinceEpoch() >= run.startedSecs - 1) {
            bytes += f.size();
        }
    }
    const qint64 ms = std::max<qint64>(run.tick.restart(), 1);
    if (bytes >= run.bytes) {
        const quint64 now = (bytes - run.bytes) * 1000 / quint64(ms);
        run.speed = run.speed == 0 ? now : (run.speed * 7 + now * 3) / 10;
    }
    run.bytes = bytes;
}

void AptWatch::report(Run &run)
{
    Job *job = m_service->job(run.jobId);
    if (!job || job->finished) {
        return;
    }
    const uint packages = uint(run.debs.size() + run.configureOnly.size() + run.removes.size());
    const bool installing = packages > 0;

    if (run.mode == Mode::Helper) {
        return;
    }
    if (!installing) {
        if (run.mode == Mode::PackageKit) {
            return;
        }
        QVariantMap c = {{QStringLiteral("bytes"), run.bytes}, {QStringLiteral("totalBytes"), run.totalBytes}, {QStringLiteral("speed"), run.speed}};
        if (run.totalBytes > 0) {
            c.insert(QStringLiteral("progress"), std::min(1.0, double(run.bytes) / double(run.totalBytes)));
            c.insert(QStringLiteral("left"), Text::sizeOf(std::min(run.bytes, run.totalBytes), run.totalBytes));
        } else {
            c.insert(QStringLiteral("progress"), -1.0);
            c.insert(QStringLiteral("left"), run.bytes > 0 ? Text::tr("%1 downloaded").arg(Text::size(run.bytes)) : QString());
        }
        c.insert(QStringLiteral("right"), run.speed > 0 ? Text::speed(run.speed) : QString());
        if (!job->relayWaiting) {
            c.insert(QStringLiteral("state"), QStringLiteral("downloading"));
        }
        m_service->change(job, c);
        return;
    }

    uint done = 0;
    for (const QString &p : std::as_const(run.debs)) {
        done += run.unpacked.contains(p) ? 1 : 0;
        done += run.installed.contains(p) ? 1 : 0;
    }
    uint finished = 0;
    for (const QString &p : std::as_const(run.debs)) {
        finished += run.installed.contains(p) ? 1 : 0;
    }
    for (const QString &p : std::as_const(run.configureOnly)) {
        done += run.installed.contains(p) ? 1 : 0;
        finished += run.installed.contains(p) ? 1 : 0;
    }
    for (const QString &p : std::as_const(run.removes)) {
        done += run.removed.contains(p) ? 1 : 0;
        finished += run.removed.contains(p) ? 1 : 0;
    }
    const uint steps = uint(run.debs.size() * 2 + run.configureOnly.size() + run.removes.size());
    const uint shown = std::min(packages, finished + (run.current.isEmpty() ? 0 : 1));
    QString left;
    if (!run.current.isEmpty()) {
        const QString bare = AppInfoLookup::bareName(run.current);
        left = run.currentAction == QLatin1String("unpack")      ? Text::tr("Unpacking %1").arg(bare)
               : run.currentAction == QLatin1String("configure") ? Text::tr("Setting up %1").arg(bare)
                                                                  : Text::tr("Removing %1").arg(bare);
    } else {
        left = Text::tr("Getting ready");
    }
    QVariantMap c = {{QStringLiteral("right"), Text::count(std::max<uint>(shown, 1), packages)},
                     {QStringLiteral("step"), shown},
                     {QStringLiteral("steps"), packages}};
    if (!job->relayWaiting) {
        c.insert(QStringLiteral("left"), left);
    }
    if (run.mode != Mode::PackageKit) {
        c.insert(QStringLiteral("progress"), steps ? std::min(1.0, double(done) / double(steps)) : -1.0);
        if (!job->relayWaiting) {
            c.insert(QStringLiteral("state"), QStringLiteral("installing"));
        }
    }
    m_service->change(job, c);
}

void AptWatch::finishRun(Run &run)
{
    Job *job = m_service->job(run.jobId);
    if (!job || job->finished || run.mode == Mode::PackageKit || run.mode == Mode::Helper) {
        return;
    }
    const bool installing = !(run.debs.isEmpty() && run.configureOnly.isEmpty() && run.removes.isEmpty());
    bool ok = true;
    QString message;
    if (installing) {
        for (const QString &p : std::as_const(run.debs)) {
            ok = ok && run.installed.contains(p);
        }
        for (const QString &p : std::as_const(run.configureOnly)) {
            ok = ok && run.installed.contains(p);
        }
        for (const QString &p : std::as_const(run.removes)) {
            ok = ok && run.removed.contains(p);
        }
        if (!ok) {
            message = Text::tr("Something went wrong while installing. Show details to see what happened.");
        }
    } else if (run.totalBytes > 0 && run.bytes < run.totalBytes * 98 / 100) {
        ok = false;
        message = Text::tr("The download didn't finish.");
    } else if (run.mode == Mode::Own) {
        // Stopped at apt's question, or only downloading: nothing to show.
        m_service->drop(job);
        return;
    } else {
        return;
    }
    if (run.mode == Mode::Relay) {
        m_outcomes.insert(run.jobId, {ok, message});
        return;
    }
    m_service->finish(job, ok, message);
}

bool AptWatch::outcome(const QString &jobId, bool *ok, QString *message) const
{
    if (!m_outcomes.contains(jobId)) {
        return false;
    }
    *ok = m_outcomes.value(jobId).first;
    *message = m_outcomes.value(jobId).second;
    return true;
}

void AptWatch::poll()
{
    for (auto it = m_runs.begin(); it != m_runs.end();) {
        Run &run = *it;
        readLogs(run);
        const bool installing = !(run.debs.isEmpty() && run.configureOnly.isEmpty() && run.removes.isEmpty());
        if (!installing && (run.mode == Mode::Own || run.mode == Mode::Relay)) {
            measureDownload(run);
        }
        if (!Proc::alive(run.pid)) {
            readLogs(run);
            report(run);
            finishRun(run);
            it = m_runs.erase(it);
            continue;
        }
        report(run);
        ++it;
    }
    for (auto it = m_ignored.begin(); it != m_ignored.end();) {
        it = Proc::alive(*it) ? std::next(it) : m_ignored.erase(it);
    }
    if (m_runs.isEmpty()) {
        m_poll.stop();
    }
}

Hooks::Hooks(AptWatch *apt, QObject *parent)
    : QObject(parent)
    , m_apt(apt)
{
}

bool Hooks::fromRoot()
{
    if (!calledFromDBus()) {
        return true;
    }
    return connection().interface()->serviceUid(message().service()).value() == 0;
}

void Hooks::AptRun(uint pid, const QString &listFile, qulonglong dpkgLogPos, qulonglong termLogPos)
{
    if (fromRoot()) {
        m_apt->aptRun(pid, listFile, dpkgLogPos, termLogPos);
    }
}

void Hooks::DpkgRun(uint pid, qulonglong dpkgLogPos)
{
    if (fromRoot()) {
        m_apt->dpkgRun(pid, dpkgLogPos);
    }
}
