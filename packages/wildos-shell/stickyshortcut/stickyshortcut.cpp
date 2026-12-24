/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stickyshortcut.h"

#include <wayland_server.h>
#include <window.h>
#include <workspace.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFileInfo>

#include <linux/input-event-codes.h>

namespace WildOS
{

namespace
{
// Games tap Shift all the time, and a prompt over one takes its keyboard
// away, so as on Windows it never comes up while one is played: a Steam
// game (wildos-proton's game mode leaves a marker for as long as one runs)
// or anything full screen.
bool gaming()
{
    if (QFileInfo::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/wildos-gaming"))) {
        return true;
    }
    const KWin::Window *active = KWin::workspace()->activeWindow();
    return active && active->isFullScreen();
}
}

namespace
{
constexpr std::chrono::milliseconds gap{1000};
constexpr int tapsNeeded = 5;

bool isShift(quint32 code)
{
    return code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT;
}
}

StickyShortcut::StickyShortcut()
    // After slow and bounce keys, so only presses they let through count,
    // and ahead of the lock screen and global shortcuts, which keep the
    // keys they use from the filters after them.
    : KWin::InputEventFilter(KWin::InputFilterOrder::StickyKeys)
    , m_configWatcher(KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("kaccessrc"))))
{
    const QLatin1String groupName("Keyboard");
    connect(m_configWatcher.get(), &KConfigWatcher::configChanged, this, [this, groupName](const KConfigGroup &group) {
        if (group.name() == groupName) {
            loadConfig(group);
        }
    });
    loadConfig(m_configWatcher->config()->group(groupName));
}

void StickyShortcut::loadConfig(const KConfigGroup &group)
{
    const bool allowed = group.readEntry<bool>("WildOSStickyShortcut", true);
    if (allowed == m_installed) {
        return;
    }
    m_installed = allowed;
    reset();
    m_held.clear();
    if (allowed) {
        KWin::input()->installInputEventFilter(this);
    } else {
        KWin::input()->uninstallInputEventFilter(this);
    }
}

void StickyShortcut::reset()
{
    m_down.reset();
    m_taps = 0;
}

bool StickyShortcut::keyboardKey(KWin::KeyboardKeyEvent *event)
{
    if (event->state == KWin::KeyboardKeyState::Repeated) {
        return false;
    }
    const quint32 code = event->nativeScanCode;
    const bool pressed = event->state == KWin::KeyboardKeyState::Pressed;
    const bool othersHeld = !m_held.isEmpty();
    if (pressed) {
        m_held.insert(code);
    } else {
        m_held.remove(code);
    }

    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        reset();
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (pressed) {
        if (isShift(code) && !othersHeld) {
            if (m_taps > 0 && now - m_lastPress > gap) {
                m_taps = 0;
            }
            m_down = code;
            m_lastPress = now;
        } else {
            reset();
        }
        return false;
    }

    if (!m_down || *m_down != code) {
        return false;
    }
    // Any other key since this Shift went down has already cleared m_down.
    const bool counted = now - m_lastPress <= gap;
    m_down.reset();
    if (!counted) {
        m_taps = 0;
        return false;
    }
    if (++m_taps < tapsNeeded) {
        return false;
    }
    m_taps = 0;
    if (gaming()) {
        return false;
    }
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.wildos.SystemDialogs"), QStringLiteral("/Dialogs"), QStringLiteral("org.wildos.SystemDialogs"),
                                                  QStringLiteral("StickyKeysShortcut"));
    // KWin never waits on another process.
    QDBusConnection::sessionBus().asyncCall(message);
    return false;
}

}

#include "moc_stickyshortcut.cpp"
