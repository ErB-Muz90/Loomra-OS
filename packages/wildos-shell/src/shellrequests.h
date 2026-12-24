#pragma once

#include <QObject>
#include <QQmlEngine>

// Requests from outside plasmashell for the Loomra OS plasmoids: KWin's hot
// corners and touchpad gestures open Start's app list or the notifications
// card through it. plasmashell owns org.kde.plasmashell, and this registers
// on that connection:
//
//   service    org.kde.plasmashell
//   path       /org/wildos/Shell
//   interface  org.wildos.Shell
//   ToggleAllApps(int x, int y)        Start at All apps, or closes Start
//   ToggleNotifications(int x, int y)  the clock's notifications card, or
//                                      closes it
//   TaskbarHidden(int x, int y, bool)  KWin's org.wildos.taskbarreveal: an
//                                      auto-hiding taskbar slid out (true)
//                                      or in (false)
//   Open(QString what, QString screen) KWin's org.wildos.windowkeys: the
//                                      Windows key shortcuts for the Start
//                                      button's menu ("startmenu"), quick
//                                      settings ("quicksettings") and the
//                                      clock ("calendar"), on the screen of
//                                      that name
//
// x and y are a point in global (logical) coordinates; only the taskbar on
// the screen holding that point answers, so each screen's Start and clock do
// not all open at once. Open asks the taskbar on the named screen first and,
// when nothing there answers (a screen without a taskbar), asks again with
// no name, which the main screen's taskbar takes. Other sessions call these
// methods; keep them stable.
class ShellRequests : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit ShellRequests(QObject *parent = nullptr);

    // Called from an openRequested handler that took the request, so it is
    // not asked again of the main screen.
    Q_INVOKABLE void answer();

Q_SIGNALS:
    void allAppsRequested(int x, int y);
    void notificationsRequested(int x, int y);
    void taskbarHiddenChanged(int x, int y, bool hidden);
    // `screen` is a screen's name, or empty for the main screen.
    void openRequested(const QString &what, const QString &screen);
};
