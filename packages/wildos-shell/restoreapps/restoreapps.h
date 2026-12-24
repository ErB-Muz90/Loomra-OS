/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <plugin.h>

#include <QTimer>

class QDBusServiceWatcher;
class QProcess;

namespace KWin
{
class Window;
}

namespace WildOS
{

// Settings > Accounts > Sign-in options > "Restart my apps when I sign back
// in" is Plasma's restorePreviousLogout. Plasma writes down the open apps
// only while signing out (plasma-fallback-session-save for Wayland apps,
// ksmserver's own list for X11 apps that take part in session management)
// and opens that list at every sign-in until the next sign-out writes a new
// one. After a power cut, a held power button or a shutdown an app stopped,
// no new list is written, so the apps from some earlier sign-out came back
// at every start, including ones closed long before (#252).
//
// So while the setting is on, this writes Plasma's list again whenever a
// window opens or closes, with Plasma's own program, so a sign-in after any
// kind of shutdown opens what was open at the end and nothing else. It
// waits until this sign-in's apps have been opened from the old list, and
// it stops while Plasma is signing out, when windows close one by one and
// Plasma writes the list itself. X11 apps' list can't be rewritten from
// here, so once it has been used it is emptied: a clean sign-out writes it
// again, and after a power cut those apps don't come back stale.
class RestoreApps : public KWin::Plugin
{
    Q_OBJECT

public:
    RestoreApps();
    ~RestoreApps() override;

private:
    static bool counts(const KWin::Window *window);
    static bool restoringPreviousLogout();

    void checkRestoreDone();
    void ready();
    void schedule();
    void save();
    void setEnding(bool ending);
    void emptyX11List();
    int openWindows() const;

    // Window changes come in bursts (an app opening its main window and a
    // dialog, a sign-in opening several apps), so the list is written once
    // they settle.
    QTimer m_settle;
    QTimer m_restorePoll;
    QTimer m_afterShutdown;
    int m_restorePolls = 0;
    bool m_ready = false;
    bool m_ending = false;
    bool m_again = false;
    QProcess *m_save = nullptr;
    QDBusServiceWatcher *m_shutdown = nullptr;
};

}
