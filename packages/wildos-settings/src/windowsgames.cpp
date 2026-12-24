#include "windowsgames.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace
{
const QString protonTool = QStringLiteral("/usr/bin/wildos-proton");
const QString drivesHelper = QStringLiteral("/usr/libexec/wildos/settings-windows-drives");
}

WindowsGames::WindowsGames(QObject *parent)
    : QObject(parent)
{
    refresh();
}

bool WindowsGames::available() const
{
    return QFile::exists(protonTool);
}

void WindowsGames::refresh()
{
    if (!available()) {
        return;
    }
    auto status = new QProcess(this);
    connect(status, &QProcess::finished, this, [this, status] {
        status->deleteLater();
        const QJsonObject s = QJsonDocument::fromJson(status->readAllStandardOutput()).object();
        m_steam = s.value(QStringLiteral("steam")).toBool();
        m_steamRunning = s.value(QStringLiteral("steamRunning")).toBool();
        m_installed = s.value(QStringLiteral("installed")).toString();
        m_pinned = s.value(QStringLiteral("pinned")).toString();
        m_sizeMB = s.value(QStringLiteral("sizeMB")).toInt();
        m_default = s.value(QStringLiteral("default")).toBool(true);
        m_defaultApplied = s.value(QStringLiteral("defaultApplied")).toBool();
        m_hdr = s.value(QStringLiteral("hdr")).toString() != QLatin1String("off");
        QHash<QString, QStringList> gamesByMount;
        for (const QJsonValue &d : s.value(QStringLiteral("drives")).toArray()) {
            QStringList games;
            for (const QJsonValue &g : d.toObject().value(QStringLiteral("games")).toArray()) {
                games << g.toString();
            }
            gamesByMount.insert(d.toObject().value(QStringLiteral("mount")).toString(), games);
        }

        auto list = new QProcess(this);
        connect(list, &QProcess::finished, this, [this, list, gamesByMount] {
            list->deleteLater();
            m_drives.clear();
            for (const QJsonValue &v : QJsonDocument::fromJson(list->readAllStandardOutput()).array()) {
                const QJsonObject d = v.toObject();
                const QString label = d.value(QStringLiteral("label")).toString();
                const bool windows = d.value(QStringLiteral("windows")).toBool();
                const int size = d.value(QStringLiteral("sizeGB")).toInt();
                QString name = !label.isEmpty() ? label
                    : windows                   ? tr("Windows drive")
                                                : tr("Drive");
                name = tr("%1 (%2 GB)").arg(name).arg(size);
                const QString startup = d.value(QStringLiteral("startup")).toString();
                QVariantMap drive{
                    {QStringLiteral("uuid"), d.value(QStringLiteral("uuid")).toString()},
                    {QStringLiteral("name"), name},
                    {QStringLiteral("startup"), !startup.isEmpty()},
                    {QStringLiteral("windows"), windows},
                    {QStringLiteral("games"), gamesByMount.value(startup)},
                };
                m_drives << drive;
            }
            Q_EMIT changed();
        });
        list->start(drivesHelper, {QStringLiteral("list")});
    });
    status->start(protonTool, {QStringLiteral("status")});
}

void WindowsGames::runProton(const QStringList &args, bool thenRefresh)
{
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process, thenRefresh](int code) {
        process->deleteLater();
        if (code != 0) {
            Q_EMIT failed(tr("The setting could not be changed."));
        }
        if (thenRefresh) {
            refresh();
        }
    });
    process->start(protonTool, args);
}

void WindowsGames::install()
{
    if (m_installer) {
        return;
    }
    m_progress = 0;
    m_unpacking = false;
    Q_EMIT changed();
    m_installer = new QProcess(this);
    connect(m_installer, &QProcess::readyReadStandardOutput, this, [this] {
        while (m_installer->canReadLine()) {
            const QString line = QString::fromUtf8(m_installer->readLine()).trimmed();
            if (line == QLatin1String("progress unpack")) {
                m_unpacking = true;
            } else if (line.startsWith(QLatin1String("progress "))) {
                bool ok = false;
                const int value = line.mid(9).toInt(&ok);
                if (ok) {
                    m_progress = value;
                }
            }
            Q_EMIT changed();
        }
    });
    connect(m_installer, &QProcess::finished, this, [this](int code) {
        m_installer->deleteLater();
        m_installer = nullptr;
        m_progress = -1;
        m_unpacking = false;
        if (code == 3) {
            Q_EMIT failed(tr("Install Steam from the Store and open it once first."));
        } else if (code == 5) {
            Q_EMIT failed(tr("The download did not match what Loomra OS expects, so it was not used. Try again later."));
        } else if (code != 0) {
            Q_EMIT failed(tr("Loomra OS Proton could not be downloaded. Check you're online and try again."));
        }
        refresh();
    });
    m_installer->start(protonTool, {QStringLiteral("install")});
}

void WindowsGames::setUseByDefault(bool on)
{
    m_default = on;
    Q_EMIT changed();
    runProton({QStringLiteral("default"), on ? QStringLiteral("on") : QStringLiteral("off")});
}

void WindowsGames::setHdr(bool on)
{
    m_hdr = on;
    Q_EMIT changed();
    runProton({QStringLiteral("hdr"), on ? QStringLiteral("auto") : QStringLiteral("off")});
}

void WindowsGames::syncAfterDrive()
{
    m_driveBusy.clear();
    runProton({QStringLiteral("sync")});
}

void WindowsGames::useDrive(const QString &uuid)
{
    if (!m_driveBusy.isEmpty()) {
        return;
    }
    m_driveBusy = uuid;
    Q_EMIT changed();
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (code == 14) {
            Q_EMIT failed(tr("Windows left this drive hibernated, because Fast Startup is on. In Windows, open Control Panel, "
                             "Power Options, \"Choose what the power buttons do\", untick \"Turn on fast startup\" and shut "
                             "down. Then try again."));
        } else if (code == 15) {
            Q_EMIT failed(tr("Windows did not shut down cleanly last time. Start Windows, shut it down normally, then try again."));
        } else if (code == 126 || code == 127) {
            Q_EMIT failed(tr("Nothing was changed because the password was not given."));
        } else if (code != 0) {
            Q_EMIT failed(tr("The drive could not be set up."));
        }
        syncAfterDrive();
    });
    process->start(QStringLiteral("pkexec"), {drivesHelper, QStringLiteral("add"), uuid});
}

void WindowsGames::stopDrive(const QString &uuid)
{
    if (!m_driveBusy.isEmpty()) {
        return;
    }
    m_driveBusy = uuid;
    Q_EMIT changed();
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (code == 126 || code == 127) {
            Q_EMIT failed(tr("Nothing was changed because the password was not given."));
        } else if (code != 0) {
            Q_EMIT failed(tr("The drive could not be changed."));
        }
        syncAfterDrive();
    });
    process->start(QStringLiteral("pkexec"), {drivesHelper, QStringLiteral("remove"), uuid});
}
