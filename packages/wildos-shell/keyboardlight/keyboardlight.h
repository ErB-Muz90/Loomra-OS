/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input_event_spy.h>
#include <plugin.h>

#include <KConfigWatcher>

#include <QTimer>

namespace WildOS
{

// Turns the keyboard's backlight off after a while without typing, the
// pointer moving or a touch, and back on at the next one, as Windows laptops
// do. It goes by input alone: a video playing keeps the screen awake but not
// the keyboard light, which an idle timer could not tell apart (#153).
// Settings > Bluetooth and devices > Keyboard picks the wait: wildosrc
// [KeyboardLight] OffAfter, in seconds, 0 for never. Brightness stays
// Plasma's (PowerDevil, which the Fn keys change); this only borrows it,
// and never waits on it, so KWin is never held up.
class KeyboardLight : public KWin::Plugin, public KWin::InputEventSpy
{
    Q_OBJECT

public:
    KeyboardLight();
    ~KeyboardLight() override;

    void pointerMotion(KWin::PointerMotionEvent *event) override;
    void pointerButton(KWin::PointerButtonEvent *event) override;
    void pointerAxis(KWin::PointerAxisEvent *event) override;
    void keyboardKey(KWin::KeyboardKeyEvent *event) override;
    void touchDown(qint32 id, const QPointF &pos, std::chrono::microseconds time) override;

private:
    void loadConfig();
    void activity();
    void turnOff();

    KConfigWatcher::Ptr m_configWatcher;
    QTimer m_timer;
    bool m_installed = false;
    // The brightness to put back, while the light is off because of this.
    int m_saved = -1;
};

}
