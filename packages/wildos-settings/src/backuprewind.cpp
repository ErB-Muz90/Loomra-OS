#include "backuprewind.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace
{
const QString tool = QStringLiteral("/usr/libexec/wildos/rewind");
const QString helper = QStringLiteral("/usr/libexec/wildos/settings-rewind");
const QString pcIndex = QStringLiteral("/.snapshots/rewind/index.json");
const QString config = QStringLiteral("/etc/wildos/rewind.conf");

QJsonObject lastJson(QProcess *p)
{
    const QList<QByteArray> lines = p->readAllStandardOutput().trimmed().split('\n');
    return QJsonDocument::fromJson(lines.isEmpty() ? QByteArray() : lines.last()).object();
}
}

BackupRewind::BackupRewind(QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &BackupRewind::readPc);
    for (const QString &path : {pcIndex, config}) {
        if (QFileInfo::exists(path)) {
            m_watcher.addPath(path);
        }
    }
    refresh();
}

bool BackupRewind::installed() const
{
    return QFileInfo::exists(tool);
}

bool BackupRewind::backupInstalled() const
{
    return !QStandardPaths::findExecutable(QStringLiteral("wildos-backup")).isEmpty();
}

void BackupRewind::refresh()
{
    readPc();
    readDrive();
}

void BackupRewind::readPc()
{
    if (!installed() || m_pcRun) {
        return;
    }
    m_pcRun = new QProcess(this);
    QProcess *p = m_pcRun;
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        const QJsonObject o = lastJson(p);
        m_supported = o.value(QStringLiteral("supported")).toBool();
        m_enabled = o.value(QStringLiteral("enabled")).toBool(true);
        m_interval = o.value(QStringLiteral("interval")).toString(QStringLiteral("hour"));
        m_spaceGb = o.value(QStringLiteral("space_gb")).toInt(20);
        m_usedBytes = o.value(QStringLiteral("used_bytes")).toDouble();
        const QJsonArray snaps = o.value(QStringLiteral("snapshots")).toArray();
        m_pcCount = int(snaps.size());
        m_pcOldest = QDateTime();
        for (const QJsonValue &v : snaps) {
            const QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(v.toObject().value(QStringLiteral("time")).toDouble()));
            if (!m_pcOldest.isValid() || t < m_pcOldest) {
                m_pcOldest = t;
            }
        }
        // The index appears with the first version, and is replaced (not
        // written over) each time, which drops the watch.
        for (const QString &path : {pcIndex, config}) {
            if (QFileInfo::exists(path) && !m_watcher.files().contains(path)) {
                m_watcher.addPath(path);
            }
        }
        Q_EMIT changed();
    });
    p->start(tool, {QStringLiteral("status"), QStringLiteral("--json")});
}

void BackupRewind::readDrive()
{
    if (!backupInstalled() || m_driveRun) {
        return;
    }
    m_driveRun = new QProcess(this);
    QProcess *p = m_driveRun;
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        const QJsonObject o = lastJson(p);
        m_driveState = o.value(QStringLiteral("state")).toString(QStringLiteral("failed"));
        m_driveName = o.value(QStringLiteral("driveName")).toString();
        m_lastBackup = QDateTime::fromString(o.value(QStringLiteral("lastBackup")).toString(), Qt::ISODate);
        const QJsonArray snaps = o.value(QStringLiteral("snapshots")).toArray();
        m_driveCount = int(snaps.size());
        m_driveOldest = snaps.isEmpty() ? QDateTime()
                                        : QDateTime::fromString(snaps.first().toObject().value(QStringLiteral("time")).toString(), Qt::ISODateWithMs);
        const double total = o.value(QStringLiteral("driveTotal")).toDouble();
        m_driveFull = total > 0 ? o.value(QStringLiteral("driveUsed")).toDouble() / total : -1;
        Q_EMIT changed();
    });
    p->start(QStandardPaths::findExecutable(QStringLiteral("wildos-backup")), {QStringLiteral("--rewind-status")});
}

void BackupRewind::set(bool on, const QString &interval, int spaceGb)
{
    if (m_busy) {
        return;
    }
    m_busy = true;
    m_error.clear();
    Q_EMIT busyChanged();
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        // 126 and 127: the password prompt was dismissed.
        if (status != QProcess::NormalExit || (code != 0 && code != 126 && code != 127)) {
            m_error = tr("Something went wrong. Nothing was changed.");
        }
        m_busy = false;
        Q_EMIT busyChanged();
        readPc();
    });
    p->start(QStringLiteral("pkexec"), {helper, QStringLiteral("set"), on ? QStringLiteral("on") : QStringLiteral("off"), interval, QString::number(spaceGb)});
}

void BackupRewind::openBackup()
{
    const QString program = QStandardPaths::findExecutable(QStringLiteral("wildos-backup"));
    if (!program.isEmpty()) {
        QProcess::startDetached(program, {});
    }
}
