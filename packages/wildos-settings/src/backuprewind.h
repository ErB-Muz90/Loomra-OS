#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>

class QProcess;

// Settings > System > Backup and Rewind: Rewind's versions on this PC
// (wildos-recovery's rewind tool, read with `rewind status --json` and
// changed through its root helper settings-rewind) and what the Backup
// app's drive holds (`wildos-backup --rewind-status`, which never asks for
// a password and answers from what it last saw when the drive is away).
class BackupRewind : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The rewind tool is installed.
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // This PC's disk can keep versions (Btrfs with /home a subvolume).
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    // "15min", "hour" or "day"
    Q_PROPERTY(QString interval READ interval NOTIFY changed)
    Q_PROPERTY(int spaceGb READ spaceGb NOTIFY changed)
    Q_PROPERTY(double usedBytes READ usedBytes NOTIFY changed)
    Q_PROPERTY(int pcCount READ pcCount NOTIFY changed)
    Q_PROPERTY(QDateTime pcOldest READ pcOldest NOTIFY changed)

    Q_PROPERTY(bool backupInstalled READ backupInstalled NOTIFY changed)
    // Backup's answer: "ready", "notSetUp", "noDrive", "noBackups",
    // "needPassword", "locked", "failed", or "" until it has answered.
    Q_PROPERTY(QString driveState READ driveState NOTIFY changed)
    Q_PROPERTY(QString driveName READ driveName NOTIFY changed)
    Q_PROPERTY(QDateTime lastBackup READ lastBackup NOTIFY changed)
    Q_PROPERTY(QDateTime driveOldest READ driveOldest NOTIFY changed)
    Q_PROPERTY(int driveCount READ driveCount NOTIFY changed)
    // How full the drive is, 0 to 1, or -1 when it isn't plugged in.
    Q_PROPERTY(double driveFull READ driveFull NOTIFY changed)

    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY busyChanged)

public:
    explicit BackupRewind(QObject *parent = nullptr);

    bool installed() const;
    bool supported() const { return m_supported; }
    bool enabled() const { return m_enabled; }
    QString interval() const { return m_interval; }
    int spaceGb() const { return m_spaceGb; }
    double usedBytes() const { return m_usedBytes; }
    int pcCount() const { return m_pcCount; }
    QDateTime pcOldest() const { return m_pcOldest; }
    bool backupInstalled() const;
    QString driveState() const { return m_driveState; }
    QString driveName() const { return m_driveName; }
    QDateTime lastBackup() const { return m_lastBackup; }
    QDateTime driveOldest() const { return m_driveOldest; }
    int driveCount() const { return m_driveCount; }
    double driveFull() const { return m_driveFull; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void set(bool on, const QString &interval, int spaceGb);
    Q_INVOKABLE void openBackup();

Q_SIGNALS:
    void changed();
    void busyChanged();

private:
    void readPc();
    void readDrive();

    QFileSystemWatcher m_watcher;
    QPointer<QProcess> m_pcRun;
    QPointer<QProcess> m_driveRun;
    bool m_supported = false;
    bool m_enabled = true;
    QString m_interval = QStringLiteral("hour");
    int m_spaceGb = 20;
    double m_usedBytes = 0;
    int m_pcCount = 0;
    QDateTime m_pcOldest;
    QString m_driveState;
    QString m_driveName;
    QDateTime m_lastBackup;
    QDateTime m_driveOldest;
    int m_driveCount = 0;
    double m_driveFull = -1;
    bool m_busy = false;
    QString m_error;
};
