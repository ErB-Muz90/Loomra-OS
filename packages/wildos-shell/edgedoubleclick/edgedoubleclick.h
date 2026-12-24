/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input_event.h>
#include <input_event_spy.h>
#include <plugin.h>
#include <window.h>

#include <QPointer>

#include <chrono>

namespace WildOS
{

// Windows' double click on a window's top or bottom edge: the window grows
// to the full height of its screen and keeps its width. A double click
// there again puts it back.
//
// It only watches the pointer. KWin's decoration still gets both clicks and
// starts and ends a resize for each, which moves nothing; the height
// changes once the second click is let go, after that resize is over.
// Windows that draw their own frame (no KWin decoration) are left to
// themselves.
class EdgeDoubleClick : public KWin::Plugin, public KWin::InputEventSpy
{
    Q_OBJECT

public:
    EdgeDoubleClick();
    ~EdgeDoubleClick() override;

    void pointerButton(KWin::PointerButtonEvent *event) override;

private:
    // The window whose top or bottom resize edge is at pos, if any.
    KWin::Window *edgeWindow(const QPointF &pos) const;

    QPointer<KWin::Window> m_window;
    QPointF m_pressAt;
    std::chrono::microseconds m_pressTime{0};
    int m_presses = 0;
    bool m_armed = false;
};

}
