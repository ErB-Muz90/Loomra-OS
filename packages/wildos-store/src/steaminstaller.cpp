#include "steaminstaller.h"

#include "timing.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QFileInfo>
#include <QTimer>

namespace
{
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-steam");

// settings-steam's exit codes.
QString failureText(int code)
{
    switch (code) {
    case 3:
        return SteamInstaller::tr("Steam needs 32-bit apps, which Strict and Maximum protection keep off. "
                                  "Choose another level in Settings > Privacy and security, then try again.");
    case 4:
        return SteamInstaller::tr("Couldn't reach Valve's download. Check you're online and try again.");
    case 5:
        return SteamInstaller::tr("Valve's download wasn't the Steam package it should be, so nothing was installed. Try again later.");
    case 7:
        return SteamInstaller::tr("Steam is installed, but the 32-bit parts it needs couldn't be. Steam asks for them when it first opens.");
    case 8:
        return SteamInstaller::tr("Steam is installed, but 32-bit apps couldn't be turned on. "
                                  "Turn on Steam and 32-bit apps in Settings > Privacy and security.");
    default:
        return SteamInstaller::tr("Steam couldn't be installed. Try again in a few minutes.");
    }
}
}

SteamInstaller::SteamInstaller(QObject *parent)
    : QObject(parent)
{
}

SteamInstaller::~SteamInstaller()
{
    // The helper keeps going as root if the Store closes. QProcess would
    // try to kill it, which a process run through pkexec doesn't allow,
    // and then wait for it, so it is let go instead.
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->setParent(nullptr);
    }
}

bool SteamInstaller::isAvailable()
{
    return QFileInfo(helper).isExecutable();
}

bool SteamInstaller::restartPending()
{
    if (!QFileInfo::exists(QStringLiteral("/etc/wildos/32bit"))) {
        return false;
    }
    QFile cmdline(QStringLiteral("/proc/cmdline"));
    if (!cmdline.open(QIODevice::ReadOnly)) {
        return false;
    }
    return cmdline.readAll().split(' ').contains(QByteArrayLiteral("ia32_emulation=0"));
}

void SteamInstaller::restartComputer()
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"), QStringLiteral("org.kde.Shutdown"),
                                                  QStringLiteral("logoutAndReboot"));
    QDBusConnection::sessionBus().asyncCall(message, 600000);
}

bool SteamInstaller::isRunning() const
{
    return m_process && m_process->state() != QProcess::NotRunning;
}

void SteamInstaller::install(int job)
{
    // Failing straight away is still reported from the event loop, as the
    // caller is in the middle of starting the job.
    auto failSoon = [this, job](const QString &error) {
        QTimer::singleShot(0, this, [this, job, error] {
            Q_EMIT finished(job, false, error);
        });
    };
    if (isRunning()) {
        failSoon(tr("Steam is already being installed."));
        return;
    }
    if (!isAvailable()) {
        failSoon(tr("Installing Steam needs a newer Loomra OS. Update in Settings > Updates, then try again."));
        return;
    }
    m_job = job;
    m_failure = 0;
    m_buffer.clear();
    m_phase = QStringLiteral("auth");
    Q_EMIT progress(job, -1, m_phase, {}, -1, -1);

    auto *process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    connect(process, &QProcess::readyReadStandardOutput, this, &SteamInstaller::readLines);
    connect(process, &QProcess::readyReadStandardError, this, [process] {
        const QByteArray text = process->readAllStandardError().trimmed();
        if (!text.isEmpty()) {
            qCWarning(lcStore) << "settings-steam:" << text;
        }
    });
    connect(process, &QProcess::finished, this, [this, process, job](int code, QProcess::ExitStatus status) {
        readLines();
        process->deleteLater();
        if (status == QProcess::NormalExit && code == 0) {
            Q_EMIT finished(job, true, {});
        } else if (status == QProcess::NormalExit && (code == 126 || code == 127) && m_phase == QLatin1String("auth")) {
            // pkexec: the password prompt was closed, or the password was
            // wrong too many times.
            Q_EMIT finished(job, false, {});
        } else {
            Q_EMIT finished(job, false, failureText(m_failure ? m_failure : code));
        }
    });
    process->start(QStringLiteral("pkexec"), {helper, QStringLiteral("install")});
}

void SteamInstaller::readLines()
{
    if (!m_process) {
        return;
    }
    m_buffer += m_process->readAllStandardOutput();
    int end;
    while ((end = m_buffer.indexOf('\n')) >= 0) {
        const QString line = QString::fromUtf8(m_buffer.left(end)).trimmed();
        m_buffer.remove(0, end + 1);
        const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.isEmpty()) {
            continue;
        }
        const QString &kind = parts.constFirst();
        int percent = -1;
        if (kind == QLatin1String("step")) {
            const QString step = parts.value(1);
            m_phase = step == QLatin1String("download") ? QStringLiteral("download")
                : step == QLatin1String("32bit")        ? QStringLiteral("setup")
                                                        : QStringLiteral("install");
        } else if (kind == QLatin1String("progress")) {
            bool ok = false;
            percent = parts.value(1).toInt(&ok);
            if (!ok) {
                continue;
            }
            // apt's own halves of a step: fetching, then unpacking.
            const QString part = parts.value(2);
            if (m_phase != QLatin1String("setup") && (part == QLatin1String("download") || part == QLatin1String("install"))) {
                m_phase = part;
            } else if (m_phase == QLatin1String("auth")) {
                m_phase = QStringLiteral("download");
            }
        } else if (kind == QLatin1String("failed")) {
            m_failure = parts.value(2).toInt();
            continue;
        } else {
            continue;
        }
        Q_EMIT progress(m_job, percent, m_phase, {}, -1, -1);
    }
}
