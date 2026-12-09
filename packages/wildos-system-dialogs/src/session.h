#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>

namespace SessionInfo
{
// The account's graphical sign-in session in logind, as an id and an object
// path. A systemd user service is outside every session, so this asks
// logind for the account's display session when XDG_SESSION_ID is unset.
QString id();
QDBusObjectPath path();
}

// org.wildos.SystemDialogs on the session bus, served by the long-running
// "wildos-dialogs --session". Ctrl+Alt+Del and Settings start a short-lived
// "wildos-dialogs security" or "restart", which asks this to show the
// screen that is already loaded, so it appears at once.
//
// Windows mode (package wildos-winmode) asks two questions through it and
// waits for the answer: whether to keep Windows apps' work when the
// session ends (board 9.9), and whether a call app may have the camera and
// microphone (board 9.10).
//
// KWin's sticky keys shortcut (wildos-shell) calls StickyKeysShortcut after
// Shift is pressed five times.
//
// printer-driver (wildos-settings), as root through runuser, calls
// PrinterNotice for its setting-up toasts.
//
// wildos-game-launchers (wildos-helpers) calls ShowGameReady when a game
// launcher is installed.
class DialogsService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.SystemDialogs")

public:
    using QObject::QObject;

    static constexpr const char *serviceName = "org.wildos.SystemDialogs";
    static constexpr const char *objectPath = "/Dialogs";

    // Asks the running service; false when there is none or it did not
    // answer within a second, so the caller can show the screen itself.
    static bool forward(const QString &method);

public Q_SLOTS:
    Q_SCRIPTABLE void ShowSecurity();
    Q_SCRIPTABLE void ShowRestart();
    // action: shutdown, restart or signout; appsJson: [{app, document,
    // unsaved}]. Answers keep, discard or back.
    Q_SCRIPTABLE QString AskWindowsShutdown(const QString &action, const QString &appsJson);
    // devicesJson: {cameras: [name], microphones: [{id, name}]}. Answers
    // {"choice": "allow"|"deny", "devices": {camera, microphone}}.
    Q_SCRIPTABLE QString AskWindowsDevices(const QString &appName, const QString &devicesJson);
    // A Windows app was opened while Windows is off or asleep: a card with
    // a bar that fills over about `seconds` until Windows mode hides it
    // (the app's window is up, or the launch failed). cold: Windows starts
    // from off rather than waking.
    Q_SCRIPTABLE void ShowWindowsStarting(const QString &appName, const QString &iconName, int seconds, bool cold);
    Q_SCRIPTABLE void HideWindowsStarting();
    Q_SCRIPTABLE void StickyKeysShortcut();
    // tag: a short hex name for the printer, so each stage replaces the
    // last toast; stage: setting-up, ready, has-driver or failed.
    Q_SCRIPTABLE void PrinterNotice(const QString &tag, const QString &stage, const QString &name);
    // A game launcher was installed (wildos-game-launchers): launcher is
    // steam, heroic or lutris, desktopId the desktop file it was found by.
    // Answers shown, ready, busy or unavailable (Prompts::askGameReady).
    Q_SCRIPTABLE QString ShowGameReady(const QString &launcher, const QString &desktopId);

Q_SIGNALS:
    void securityRequested();
    void restartRequested();
    void windowsShutdownRequested(const QString &action, const QString &appsJson, const QDBusMessage &reply);
    void windowsDevicesRequested(const QString &appName, const QString &devicesJson, const QDBusMessage &reply);
    void windowsStartingRequested(const QString &appName, const QString &iconName, int seconds, bool cold);
    void windowsStartingDone();
    void stickyKeysShortcutRequested();
    void printerNoticeRequested(const QString &tag, const QString &stage, const QString &name);
    void gameReadyRequested(const QString &launcher, const QString &desktopId, const QDBusMessage &reply);
};
