/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input.h>
#include <input_event.h>
#include <plugin.h>
#include <window.h>

#include <QPointF>
#include <QPointer>
#include <QTimer>

#include <chrono>

namespace WildOS
{

// Windows' autoscroll, for every app: press the wheel down and the window
// under the pointer scrolls towards wherever the mouse is moved, faster the
// further it goes from where the wheel was pressed.
//
// As on Windows, a click (press and let go without moving) starts it and it
// runs until the next click, a turn of the wheel or Escape; pressing, moving
// and letting go scrolls only while the wheel is held.
//
// Apps that do their own thing with the middle button keep it: browsers
// (which open links in new tabs with it and have their own autoscroll),
// LibreOffice (its own autoscroll), terminals (paste) and games, including
// anything full screen. The desktop, taskbar and other shell surfaces are
// not app windows and are left alone too.
class Autoscroll : public KWin::Plugin, public KWin::InputEventFilter
{
    Q_OBJECT

public:
    Autoscroll();
    ~Autoscroll() override;

    bool pointerMotion(KWin::PointerMotionEvent *event) override;
    bool pointerButton(KWin::PointerButtonEvent *event) override;
    bool pointerAxis(KWin::PointerAxisEvent *event) override;
    bool keyboardKey(KWin::KeyboardKeyEvent *event) override;

private:
    static bool wanted(KWin::Window *window);
    void start(const QPointF &origin);
    void stop();
    void tick();

    QTimer m_timer;
    QPointer<KWin::Window> m_window;
    QPointF m_origin;
    QPointF m_pointer;
    // Fractions of a pixel carried to the next tick, so slow speeds still move.
    QPointF m_carry;
    std::chrono::steady_clock::time_point m_last;
    bool m_active = false;
    // The wheel is still down from the press that started it.
    bool m_held = false;
    // The pointer left the dead zone while the wheel was held.
    bool m_dragged = false;
    // Buttons whose press was swallowed, so their release is swallowed too.
    Qt::MouseButtons m_swallow;
    bool m_sending = false;
    bool m_scrolled = false;
};

}
