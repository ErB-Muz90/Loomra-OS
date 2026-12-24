#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class QProcess;

// Windows games on the Steam and games page: Loomra OS Proton (wildos-proton,
// run as the user) and the Windows drives games are played from
// (settings-windows-drives, through pkexec to add or remove one).
class WindowsGames : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool steamInstalled MEMBER m_steam NOTIFY changed)
    Q_PROPERTY(bool steamRunning MEMBER m_steamRunning NOTIFY changed)
    // The pinned version that is installed, or empty.
    Q_PROPERTY(QString installed MEMBER m_installed NOTIFY changed)
    Q_PROPERTY(QString pinned MEMBER m_pinned NOTIFY changed)
    Q_PROPERTY(int sizeMB MEMBER m_sizeMB NOTIFY changed)
    // Downloading or unpacking: 0 to 100, or -1 when idle.
    Q_PROPERTY(int progress MEMBER m_progress NOTIFY changed)
    Q_PROPERTY(bool unpacking MEMBER m_unpacking NOTIFY changed)
    // Chosen, and whether Steam's config says so yet (it waits for Steam to close).
    Q_PROPERTY(bool useByDefault MEMBER m_default NOTIFY changed)
    Q_PROPERTY(bool defaultApplied MEMBER m_defaultApplied NOTIFY changed)
    Q_PROPERTY(bool hdr MEMBER m_hdr NOTIFY changed)
    // [{uuid, name, sizeGB, mount, startup, windows, games: [names]}]
    Q_PROPERTY(QVariantList drives MEMBER m_drives NOTIFY changed)
    Q_PROPERTY(QString driveBusy MEMBER m_driveBusy NOTIFY changed)

public:
    explicit WindowsGames(QObject *parent = nullptr);

    bool available() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void install();
    Q_INVOKABLE void setUseByDefault(bool on);
    Q_INVOKABLE void setHdr(bool on);
    Q_INVOKABLE void useDrive(const QString &uuid);
    Q_INVOKABLE void stopDrive(const QString &uuid);

Q_SIGNALS:
    void changed();
    void failed(const QString &message);

private:
    void runProton(const QStringList &args, bool thenRefresh = true);
    void syncAfterDrive();

    bool m_steam = false;
    bool m_steamRunning = false;
    QString m_installed;
    QString m_pinned;
    int m_sizeMB = 0;
    int m_progress = -1;
    bool m_unpacking = false;
    bool m_default = true;
    bool m_defaultApplied = false;
    bool m_hdr = true;
    QVariantList m_drives;
    QString m_driveBusy;
    QProcess *m_installer = nullptr;
};
