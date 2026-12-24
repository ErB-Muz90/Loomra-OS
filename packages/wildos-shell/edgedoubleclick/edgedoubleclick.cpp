/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "edgedoubleclick.h"

#include <effect/globals.h>
#include <input.h>
#include <pointer_input.h>

#include <QGuiApplication>
#include <QStyleHints>
#include <QTimer>

#include <cmath>

namespace WildOS
{

namespace
{
// How far the pointer may drift between the two clicks.
constexpr qreal slop = 4;
// Loomra OS's decoration has a 7 px resize band outside the 1 px frame
// (wildos-shell's aurorae.qml); a little more allows for rounding at
// fractional scales.
constexpr qreal band = 9;
}

EdgeDoubleClick::EdgeDoubleClick()
{
    KWin::input()->installInputEventSpy(this);
}

EdgeDoubleClick::~EdgeDoubleClick()
{
    if (KWin::input()) {
        KWin::input()->uninstallInputEventSpy(this);
    }
}

KWin::Window *EdgeDoubleClick::edgeWindow(const QPointF &pos) const
{
    KWin::Window *window = KWin::input()->pointer()->hover();
    if (!window || window->isDeleted() || !window->isDecorated() || window->isFullScreen()
        || !window->isResizable() || !window->isMaximizable()) {
        return nullptr;
    }
    const QRectF frame = window->frameGeometry();
    const QRectF client = window->clientGeometry();
    if (pos.x() < frame.left() || pos.x() > frame.right()) {
        return nullptr;
    }
    const bool bottom = pos.y() >= client.bottom() && pos.y() <= frame.bottom() + band;
    // The band above the title bar, the top edge.
    const bool top = pos.y() < frame.top() && pos.y() >= frame.top() - band;
    return bottom || top ? window : nullptr;
}

void EdgeDoubleClick::pointerButton(KWin::PointerButtonEvent *event)
{
    if (event->button != Qt::LeftButton) {
        m_presses = 0;
        return;
    }
    if (event->state == KWin::PointerButtonState::Released) {
        if (!m_armed) {
            return;
        }
        m_armed = false;
        m_presses = 0;
        // After KWin has finished the resize the second press started.
        QTimer::singleShot(0, this, [window = m_window]() {
            if (!window || window->isDeleted()) {
                return;
            }
            const KWin::MaximizeMode mode = window->requestedMaximizeMode();
            window->maximize(KWin::MaximizeMode(mode ^ KWin::MaximizeVertical));
        });
        return;
    }

    KWin::Window *window = edgeWindow(event->position);
    if (!window) {
        m_presses = 0;
        return;
    }
    const auto interval = std::chrono::milliseconds(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    const bool second = m_presses == 1 && window == m_window
        && event->timestamp - m_pressTime <= interval
        && std::abs(event->position.x() - m_pressAt.x()) <= slop
        && std::abs(event->position.y() - m_pressAt.y()) <= slop;
    if (second) {
        m_armed = true;
        m_presses = 0;
        return;
    }
    m_window = window;
    m_pressAt = event->position;
    m_pressTime = event->timestamp;
    m_presses = 1;
}

}
