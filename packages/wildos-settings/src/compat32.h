#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>

class QFileSystemWatcher;
class QProcess;
class QTimer;

// "Steam and 32-bit apps", in Privacy and security. Loomra OS starts with the
// kernel's 32-bit layer off (ia32_emulation=0); turning it on is a boot
// option written by settings-32bit, so what was chosen and what the running
// kernel does can differ until the next start-up. Strict and Maximum
// protection keep it off, as they do hyper-threading.
class Compat32 : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available CONSTANT)
    // What was chosen; it applies from the next start-up.
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    // What the running kernel does.
    Q_PROPERTY(bool active READ active CONSTANT)
    // Switched on, but the start-up menu could not be rebuilt to match
    // (settings-32bit repair), so a restart cannot finish it.
    Q_PROPERTY(bool bootMenuFailed READ bootMenuFailed NOTIFY changed)
    // Strict or Maximum protection, which keep it off.
    Q_PROPERTY(bool locked READ locked NOTIFY changed)
    // A change is waiting for the password or being written.
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Steam from Flathub, which the performance overlay works with.
    Q_PROPERTY(bool steamInstalled READ steamInstalled NOTIFY changed)
    // "Show a performance overlay in games" (settings-game-overlay).
    Q_PROPERTY(bool overlay READ overlay NOTIFY changed)
    Q_PROPERTY(bool overlayBusy READ overlayBusy NOTIFY changed)
    // The overlay's look, written to ~/.config/MangoHud for the next game:
    // detail level 1 to 4 (frame rate, bar, standard, detailed), the corner
    // ("top-left" and so on), transparency 0 to 80 and the frame rate cap
    // (0 for none).
    Q_PROPERTY(int overlayLevel READ overlayLevel NOTIFY overlayStyleChanged)
    Q_PROPERTY(QString overlayCorner READ overlayCorner NOTIFY overlayStyleChanged)
    Q_PROPERTY(int overlayTransparency READ overlayTransparency NOTIFY overlayStyleChanged)
    Q_PROPERTY(int overlayCap READ overlayCap NOTIFY overlayStyleChanged)
    // Steam from a Debian package: Valve's own (/usr/bin/steam) or Debian's
    // steam-installer (/usr/games/steam).
    Q_PROPERTY(bool steamDeb READ steamDeb NOTIFY changed)
    // Gamescope installed for whichever Steam there is (settings-gamescope).
    Q_PROPERTY(bool gamescope READ gamescope NOTIFY changed)
    Q_PROPERTY(bool gamescopeBusy READ gamescopeBusy NOTIFY changed)
    // GameMode for this account: on unless its service is masked. It only
    // does anything while 32-bit apps are on (its helpers need them).
    Q_PROPERTY(bool gameModeInstalled READ gameModeInstalled CONSTANT)
    Q_PROPERTY(bool gameMode READ gameMode NOTIFY changed)

public:
    explicit Compat32(QObject *parent = nullptr);
    ~Compat32() override;

    bool available() const;
    bool enabled() const;
    bool bootMenuFailed() const;
    bool active() const;
    bool locked() const;
    bool busy() const { return m_busy; }
    bool steamInstalled() const;
    bool overlay() const;
    bool overlayBusy() const { return m_overlayBusy; }
    int overlayLevel() const;
    QString overlayCorner() const;
    int overlayTransparency() const;
    int overlayCap() const;
    bool gameModeInstalled() const;
    bool gameMode() const;
    bool steamDeb() const;
    bool gamescope() const;
    bool gamescopeBusy() const { return m_gamescopeBusy; }

    Q_INVOKABLE void setEnabled(bool on);
    Q_INVOKABLE void setOverlay(bool on);
    Q_INVOKABLE void setOverlayLevel(int level);
    Q_INVOKABLE void setOverlayCorner(const QString &corner);
    Q_INVOKABLE void setOverlayTransparency(int percent);
    Q_INVOKABLE void setOverlayCap(int fps);
    Q_INVOKABLE void setGameMode(bool on);
    Q_INVOKABLE void setGamescope(bool on);
    // Looks again at what is installed, as when the page is opened.
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void changed();
    void failed(const QString &message);
    void overlayStyleChanged();
    void gamescopeFailed(const QString &message);

private:
    void writeOverlayConfig() const;
    void saveOverlayStyle(const char *key, const QVariant &value);
    void nextGamescopeStep();
    void nextOverlayStep();
    bool hostOverlay() const;
    void watch();

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_settle = nullptr;
    bool m_busy = false;
    QProcess *m_switching = nullptr;
    bool m_overlayBusy = false;
    bool m_gamescopeBusy = false;
    bool m_gamescopeTurningOn = false;
    QList<QStringList> m_gamescopeSteps;
    QList<QStringList> m_overlaySteps;
};
