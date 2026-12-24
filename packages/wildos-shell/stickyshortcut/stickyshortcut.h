/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input.h>
#include <input_event.h>
#include <plugin.h>

#include <KConfigWatcher>

#include <QSet>

#include <chrono>
#include <optional>

namespace WildOS
{

// Windows' sticky keys shortcut: Shift, left or right, pressed and let go
// on its own five times in a row. Any other key in between, or held with
// Shift, starts the count again, so Ctrl+Shift and capital letters never
// add up to it. Each press has to come within a second of the one before,
// and a Shift held down for longer than that is not a tap.
// The fifth asks the session's system dialogs (wildos-dialogs, which shows
// the prompt or turns sticky keys off). It only watches: every key still
// goes on to KWin's sticky keys and the app.
//
// kaccessrc [Keyboard] WildOSStickyShortcut, Settings > Accessibility's
// switch for the shortcut, is followed live. The lock screen counts Shift
// itself (WildOS.UI AccessShortcuts), so nothing is done while it is up.
class StickyShortcut : public KWin::Plugin, public KWin::InputEventFilter
{
    Q_OBJECT

public:
    StickyShortcut();

    bool keyboardKey(KWin::KeyboardKeyEvent *event) override;

private:
    void loadConfig(const KConfigGroup &group);
    void reset();

    KConfigWatcher::Ptr m_configWatcher;
    bool m_installed = false;
    // Every key down now, so a Shift pressed while Ctrl (or anything else)
    // is held is not on its own.
    QSet<quint32> m_held;
    // The Shift pressed on its own, until it is let go.
    std::optional<quint32> m_down;
    int m_taps = 0;
    std::chrono::steady_clock::time_point m_lastPress;
};

}
