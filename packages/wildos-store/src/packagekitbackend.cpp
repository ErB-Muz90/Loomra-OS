#include "packagekitbackend.h"
#include "flatpakbackend.h"
#include "timing.h"

#include <PackageKit/Daemon>
#include <PackageKit/Details>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <limits>

using PackageKit::Daemon;
using PackageKit::Transaction;

PackageKitBackend::PackageKitBackend(QObject *parent)
    : QObject(parent)
{
    // Lets polkit ask for the password. Without this hint PackageKit
    // marks every request as non-interactive and polkit refuses at once,
    // so installs failed with "needs the administrator password" and no
    // prompt ever appeared.
    PackageKit::Daemon::global()->setHints(QStringList{QStringLiteral("interactive=true")});
}

bool PackageKitBackend::isAvailable() const
{
    auto bus = QDBusConnection::systemBus().interface();
    if (!bus) {
        return false;
    }
    return bus->isServiceRegistered(QStringLiteral("org.freedesktop.PackageKit"))
        || bus->activatableServiceNames().value().contains(QStringLiteral("org.freedesktop.PackageKit"));
}

void PackageKitBackend::start()
{
    if (!isAvailable()) {
        return;
    }
    listInstalled();
    listUpdates();

    // An hour-old catalogue is fresh enough to browse; anything older is
    // refreshed so new apps and updates show up without a manual check.
    auto watcher = new QDBusPendingCallWatcher(Daemon::getTimeSinceAction(Transaction::RoleRefreshCache), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<uint> reply = *watcher;
        // A source added since the last refresh, like the apps repository
        // an update brings, has never been read: its apps would stay
        // missing until the next hourly refresh.
        if (reply.isError() || reply.value() > 3600 || reply.value() > secondsSinceSourcesChanged()) {
            refresh();
        }
    });
}

qint64 PackageKitBackend::secondsSinceSourcesChanged()
{
    QDateTime newest = QFileInfo(QStringLiteral("/etc/apt/sources.list")).lastModified();
    QDirIterator it(QStringLiteral("/etc/apt/sources.list.d"), {QStringLiteral("*.list"), QStringLiteral("*.sources")}, QDir::Files);
    while (it.hasNext()) {
        const QDateTime changed = it.nextFileInfo().lastModified();
        if (!newest.isValid() || changed > newest) {
            newest = changed;
        }
    }
    return newest.isValid() ? newest.secsTo(QDateTime::currentDateTime()) : std::numeric_limits<qint64>::max();
}

void PackageKitBackend::refresh()
{
    if (!isAvailable()) {
        QTimer::singleShot(0, this, [this] {
            Q_EMIT refreshFinished(false);
        });
        return;
    }
    Transaction *t = Daemon::refreshCache(false);
    connect(t, &Transaction::finished, this, [this](Transaction::Exit status, uint) {
        if (status != Transaction::ExitSuccess) {
            Q_EMIT refreshFinished(false);
            return;
        }
        Q_EMIT catalogueRefreshed();
        listUpdates([this](bool ok) {
            Q_EMIT refreshFinished(ok);
        });
    });
}

void PackageKitBackend::listInstalled()
{
    auto names = std::make_shared<QSet<QString>>();
    auto versions = std::make_shared<QHash<QString, QString>>();
    Transaction *t = Daemon::getPackages(Transaction::FilterInstalled);
    connect(t, &Transaction::package, this, [names, versions](Transaction::Info, const QString &id, const QString &) {
        const QString name = Transaction::packageName(id);
        names->insert(name);
        versions->insert(name, Transaction::packageVersion(id));
    });
    connect(t, &Transaction::finished, this, [this, names, versions](Transaction::Exit status, uint) {
        if (status != Transaction::ExitSuccess) {
            return;
        }
        m_installed = *names;
        m_versions = *versions;
        m_ready = true;
        Q_EMIT installedChanged();
    });
}

void PackageKitBackend::listUpdates(std::function<void(bool ok)> done)
{
    auto ids = std::make_shared<QHash<QString, QString>>();
    Transaction *t = Daemon::getUpdates();
    connect(t, &Transaction::package, this, [ids](Transaction::Info info, const QString &id, const QString &) {
        // Blocked updates are held back on purpose and cannot be installed.
        if (info != Transaction::InfoBlocked) {
            ids->insert(Transaction::packageName(id), id);
        }
    });
    connect(t, &Transaction::finished, this, [this, ids, done](Transaction::Exit status, uint) {
        if (status != Transaction::ExitSuccess) {
            if (done) {
                done(false);
            }
            return;
        }
        m_updateIds = *ids;
        m_updateNames = ids->keys();
        Q_EMIT updatesChanged();
        if (done) {
            done(true);
        }
    });
}

void PackageKitBackend::resolveThen(const QStringList &packages, Transaction::Filters filters, int job,
                                    std::function<void(const QStringList &ids)> next)
{
    auto ids = std::make_shared<QStringList>();
    Transaction *t = Daemon::resolve(packages, filters);
    connect(t, &Transaction::package, this, [ids](Transaction::Info, const QString &id, const QString &) {
        ids->append(id);
    });
    connect(t, &Transaction::finished, this, [this, ids, job, next](Transaction::Exit status, uint) {
        if (status != Transaction::ExitSuccess || ids->isEmpty()) {
            Q_EMIT finished(job, false, tr("This app is not in the catalogue any more. Try again after the Store has refreshed."));
            return;
        }
        next(*ids);
    });
}

void PackageKitBackend::watch(int job, Transaction *transaction, bool removing, std::function<void()> retry)
{
    auto error = std::make_shared<QString>();
    auto code = std::make_shared<Transaction::Error>(Transaction::ErrorUnknown);
    auto total = std::make_shared<qint64>(0);
    m_running.insert(job, transaction);
    if (m_cancelSoon.remove(job)) {
        transaction->cancel();
    }
    Q_EMIT progress(job, -1, QStringLiteral("prepare"), {}, -1, -1);
    connect(transaction, &Transaction::percentageChanged, this, [this, job, transaction, removing, total] {
        // 101 is PackageKit's "not known yet".
        const uint pct = transaction->percentage();
        QString status;
        switch (transaction->status()) {
        case Transaction::StatusWaitingForAuth:
            status = QStringLiteral("auth");
            break;
        case Transaction::StatusWaitingForLock:
            status = QStringLiteral("wait");
            break;
        case Transaction::StatusDownload:
            status = QStringLiteral("download");
            break;
        case Transaction::StatusRemove:
            status = QStringLiteral("remove");
            break;
        case Transaction::StatusInstall:
        case Transaction::StatusUpdate:
        case Transaction::StatusCommit:
        case Transaction::StatusRunHook:
            status = removing ? QStringLiteral("remove") : QStringLiteral("install");
            break;
        default:
            status = removing ? QStringLiteral("remove") : QStringLiteral("prepare");
            break;
        }
        // The first figure PackageKit gives for what is left to download is
        // the whole download.
        const qint64 remaining = qint64(transaction->downloadSizeRemaining());
        *total = qMax(*total, remaining);
        const qint64 done = *total > 0 ? *total - remaining : -1;
        Q_EMIT progress(job, pct > 100 ? -1 : int(pct), status, {}, done, *total > 0 ? *total : -1);
    });
    connect(transaction, &Transaction::statusChanged, transaction, &Transaction::percentageChanged);
    connect(transaction, &Transaction::errorCode, this, [error, code, removing](Transaction::Error e, const QString &) {
        *error = errorText(e, removing);
        *code = e;
    });
    connect(transaction, &Transaction::finished, this, [this, job, error, code, retry](Transaction::Exit status, uint) {
        m_running.remove(job);
        // Only a plan apt could not work out is worth a second try: by then
        // nothing has been downloaded or changed.
        if (retry && status == Transaction::ExitFailed
            && (*code == Transaction::ErrorDepResolutionFailed || *code == Transaction::ErrorPackageNotFound
                || *code == Transaction::ErrorPackageIdInvalid || *code == Transaction::ErrorPackageConflicts
                || *code == Transaction::ErrorCannotRemoveSystemPackage)) {
            retry();
            return;
        }
        listInstalled();
        listUpdates();
        if (status == Transaction::ExitSuccess) {
            Q_EMIT finished(job, true, {});
        } else if (status == Transaction::ExitCancelled) {
            Q_EMIT finished(job, false, QString::fromLatin1(cancelledMarker));
        } else {
            Q_EMIT finished(job, false, error->isEmpty() ? tr("Something went wrong. Try again in a few minutes.") : *error);
        }
    });
}

void PackageKitBackend::cancel(int job)
{
    if (QPointer<Transaction> t = m_running.value(job)) {
        t->cancel();
        return;
    }
    // Still resolving the package names; cancelled as soon as it starts.
    m_cancelSoon.insert(job);
}

void PackageKitBackend::seedInstalled(const QSet<QString> &packages)
{
    if (!m_ready) {
        m_installed = packages;
    }
}

void PackageKitBackend::install(int job, const QStringList &packages)
{
    Q_EMIT progress(job, -1, QStringLiteral("prepare"), {}, -1, -1);
    resolveThen(packages, Transaction::FilterNotInstalled | Transaction::FilterArch | Transaction::FilterNewest, job, [this, job, packages](const QStringList &ids) {
        newRecommends(packages, [this, job, ids](const QStringList &extras) {
            if (extras.isEmpty()) {
                watch(job, Daemon::installPackages(ids), false);
                return;
            }
            qCInfo(lcStore) << "installing" << ids << "with" << extras.size() << "recommended packages";
            watch(job, Daemon::installPackages(ids + extras), false, [this, job, ids] {
                qCWarning(lcStore) << "installing" << ids << "with what it recommends failed, installing it alone";
                watch(job, Daemon::installPackages(ids), false);
            });
        });
    });
}

// Loomra OS turns APT::Install-Recommends off for the whole system to keep the
// base lean, but apps from Debian are packaged expecting their Recommends,
// and some only half work without them (GNOME Boxes cannot show a virtual
// machine without qemu-system-modules-spice, a Recommends of a package it
// depends on). So an app chosen in the Store gets what a plain Debian install
// would give it: apt's own plan with Recommends on, followed through the
// packages it brings. apt works that out without root and skips Recommends
// that can't be installed. Only packages new to the system are taken, as
// "+auto:" package ids, which PackageKit's apt backend installs marked as
// automatically installed, so removing the app lets them go with it.
void PackageKitBackend::newRecommends(const QStringList &packages, std::function<void(const QStringList &extras)> done)
{
    auto proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    proc->setProcessEnvironment(env);
    proc->setProcessChannelMode(QProcess::SeparateChannels);
    // A plan that removes anything is left to PackageKit, which asks first.
    QStringList args{QStringLiteral("-s"), QStringLiteral("-q"), QStringLiteral("--no-remove"),
                     QStringLiteral("-o"), QStringLiteral("APT::Install-Recommends=true"),
                     QStringLiteral("-o"), QStringLiteral("APT::Install-Suggests=false"),
                     QStringLiteral("install"), QStringLiteral("--")};
    args << packages;
    // A slow disk can hold apt up, but never the install itself.
    auto timer = new QTimer(proc);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, proc, &QProcess::kill);
    connect(proc, &QProcess::finished, this, [proc, packages, done](int exitCode, QProcess::ExitStatus exitStatus) {
        proc->deleteLater();
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            qCWarning(lcStore) << "could not work out what" << packages << "recommends:" << proc->readAllStandardError().trimmed();
            done({});
            return;
        }
        done(newPackageIds(proc->readAllStandardOutput(), packages));
    });
    connect(proc, &QProcess::errorOccurred, this, [proc, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            proc->deleteLater();
            done({});
        }
    });
    timer->start(60 * 1000);
    proc->start(QStringLiteral("apt-get"), args);
}

QStringList PackageKitBackend::newPackageIds(const QByteArray &simulation, const QStringList &skip)
{
    // "Inst name (version origins [arch])" for a package new to the system;
    // an upgrade has the installed version in brackets after the name and
    // is left as it is.
    static const QRegularExpression inst(QStringLiteral("^Inst (\\S+) \\((\\S+) .*\\[([^\\]]+)\\]\\)"));
    QSet<QString> own;
    for (const QString &name : skip) {
        own.insert(name.section(QLatin1Char(':'), 0, 0));
    }
    QStringList ids;
    const QStringList lines = QString::fromUtf8(simulation).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QRegularExpressionMatch m = inst.match(line);
        if (!m.hasMatch()) {
            continue;
        }
        const QString name = m.captured(1).section(QLatin1Char(':'), 0, 0);
        if (own.contains(name)) {
            continue;
        }
        ids << QStringLiteral("%1;%2;%3;+auto:wildos-store").arg(name, m.captured(2), m.captured(3));
    }
    return ids;
}

void PackageKitBackend::remove(int job, const QStringList &packages)
{
    Q_EMIT progress(job, -1, QStringLiteral("remove"), {}, -1, -1);
    resolveThen(packages, Transaction::FilterInstalled, job, [this, job](const QStringList &ids) {
        // Never take anything else with it: if another part of Loomra OS
        // depends on this app, PackageKit refuses and we say so. What it
        // brought with it and nothing else needs goes too.
        watch(job, Daemon::removePackages(ids, false, true), true);
    });
}

void PackageKitBackend::update(int job, const QStringList &packages)
{
    QStringList ids;
    for (const QString &name : packages) {
        if (m_updateIds.contains(name)) {
            ids << m_updateIds.value(name);
        }
    }
    if (ids.isEmpty()) {
        Q_EMIT finished(job, true, {});
        return;
    }
    Transaction *t = Daemon::updatePackages(ids);
    watch(job, t, false);
}

void PackageKitBackend::fetchDetails(const QString &key, const QStringList &packages)
{
    if (!isAvailable() || packages.isEmpty()) {
        return;
    }
    auto ids = std::make_shared<QStringList>();
    Transaction *t = Daemon::resolve(packages, Transaction::FilterArch | Transaction::FilterNewest);
    connect(t, &Transaction::package, this, [ids](Transaction::Info, const QString &id, const QString &) {
        ids->append(id);
    });
    connect(t, &Transaction::finished, this, [this, ids, key](Transaction::Exit status, uint) {
        if (status != Transaction::ExitSuccess || ids->isEmpty()) {
            return;
        }
        auto total = std::make_shared<qint64>(0);
        auto version = std::make_shared<QString>(Transaction::packageVersion(ids->constFirst()));
        Transaction *details = Daemon::getDetails(*ids);
        connect(details, &Transaction::details, this, [total](const PackageKit::Details &d) {
            *total += qint64(d.size());
        });
        connect(details, &Transaction::finished, this, [this, key, total, version](Transaction::Exit, uint) {
            Q_EMIT detailsReady(key, *total, 0, *version);
        });
    });
}

QStringList PackageKitBackend::withTransitional(const QStringList &packages, const QString &statusFile)
{
    struct Installed {
        QList<QStringList> depends;
        bool transitional = false;
    };
    QHash<QString, Installed> installed;
    QFile file(statusFile);
    if (!file.open(QIODevice::ReadOnly)) {
        return packages;
    }
    const QStringList stanzas = QString::fromUtf8(file.readAll()).split(QStringLiteral("\n\n"), Qt::SkipEmptyParts);
    for (const QString &stanza : stanzas) {
        QString name;
        bool isInstalled = false;
        Installed entry;
        const QStringList lines = stanza.split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            if (line.startsWith(QLatin1String("Package: "))) {
                name = line.mid(9).trimmed();
            } else if (line.startsWith(QLatin1String("Status: "))) {
                isInstalled = line.endsWith(QLatin1String(" installed"));
            } else if (line.startsWith(QLatin1String("Depends: ")) || line.startsWith(QLatin1String("Pre-Depends: "))) {
                const QStringList groups = line.section(QLatin1Char(':'), 1).split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (const QString &group : groups) {
                    QStringList alternatives;
                    for (const QString &item : group.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
                        const QString alt = item.trimmed().section(QLatin1Char(' '), 0, 0).section(QLatin1Char(':'), 0, 0);
                        if (!alt.isEmpty()) {
                            alternatives << alt;
                        }
                    }
                    if (!alternatives.isEmpty()) {
                        entry.depends << alternatives;
                    }
                }
            } else if (line.startsWith(QLatin1String("Description: "))) {
                const QString summary = line.mid(13).toLower();
                entry.transitional = summary.contains(QLatin1String("transitional")) || summary.contains(QLatin1String("dummy package"));
            }
        }
        if (isInstalled && !name.isEmpty()) {
            installed.insert(name, entry);
        }
    }

    QStringList out = packages;
    bool grew = true;
    while (grew) {
        grew = false;
        for (auto it = installed.cbegin(); it != installed.cend(); ++it) {
            if (!it->transitional || out.contains(it.key())) {
                continue;
            }
            // Removing what is already listed would leave this one with
            // nothing installed to satisfy one of its dependencies.
            const bool stranded = std::any_of(it->depends.cbegin(), it->depends.cend(), [&](const QStringList &alternatives) {
                bool touches = false;
                for (const QString &alt : alternatives) {
                    if (out.contains(alt)) {
                        touches = true;
                    } else if (installed.contains(alt)) {
                        return false;
                    }
                }
                return touches;
            });
            if (stranded) {
                out << it.key();
                grew = true;
            }
        }
    }
    return out;
}

QString PackageKitBackend::errorText(Transaction::Error error, bool removing)
{
    switch (error) {
    case Transaction::ErrorNoNetwork:
    case Transaction::ErrorNoCache:
    case Transaction::ErrorRepoNotAvailable:
    case Transaction::ErrorCannotFetchSources:
    case Transaction::ErrorPackageDownloadFailed:
        return tr("Loomra OS could not reach the app servers. Check your internet connection and try again.");
    case Transaction::ErrorNotAuthorized:
        return tr("This needs the administrator password, and it was not given.");
    case Transaction::ErrorNoSpaceOnDevice:
        return tr("There is not enough free space for this app.");
    case Transaction::ErrorLockRequired:
    case Transaction::ErrorCannotGetLock:
        return tr("Another app is installing software. Try again when it has finished.");
    case Transaction::ErrorTransactionCancelled:
        return tr("Cancelled.");
    case Transaction::ErrorDepResolutionFailed:
        return removing ? tr("Other parts of Loomra OS need this app, so it has to stay.")
                        : tr("This app needs parts Loomra OS can't provide right now. Try again after your next update.");
    case Transaction::ErrorCannotRemoveSystemPackage:
        // Installing it would take out a part other parts need: waiting for
        // an update doesn't change that.
        return removing ? tr("Other parts of Loomra OS need this app, so it has to stay.")
                        : tr("Installing this app would remove a part of Loomra OS that other parts need, so it wasn't installed.");
    default:
        return tr("Something went wrong. Try again in a few minutes.");
    }
}
