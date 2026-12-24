/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <effect/effect.h>
#include <input.h>

#include <QPointer>
#include <QPointF>

namespace KWin
{
class Window;
}

namespace WildOS
{

// On Windows every window, whoever draws its frame, can be resized from a
// band about 8 px wide just outside each edge, with the long double-headed
// arrow showing there. Here only windows KWin frames get that, from the
// Loomra OS decoration's resize-only borders. Apps that draw their own frame
// (GTK and GNOME apps, Chromium browsers and Electron apps, Firefox, Steam)
// bring their own margins: a few pixels, some edges only, or none, each app
// different.
//
// This effect gives those windows the same band. It watches the pointer
// ahead of KWin's other input handling; just outside an edge or corner of
// the topmost window there, it takes the pointer (KWin's mouse
// interception, which is also what shows the arrow) and a left press starts
// KWin's own resize from that edge, as a press on the decoration's border
// would. Windows KWin frames get their band from the decoration, except
// above the title bar: Aurorae keeps no resize border on the top edge, so
// this effect draws that one too. Anything above the window at that point
// (another window, a menu, the taskbar) keeps the pointer, and neither a
// maximised side nor the outer side of a tiled window has a band.
class EdgesEffect : public KWin::Effect, public KWin::InputEventFilter
{
    Q_OBJECT

public:
    EdgesEffect();
    ~EdgesEffect() override;

    bool pointerMotion(KWin::PointerMotionEvent *event) override;
    bool pointerButton(KWin::PointerButtonEvent *event) override;

    int requestedEffectChainPosition() const override
    {
        return 0;
    }

private:
    struct Hit
    {
        KWin::Window *window = nullptr;
        Qt::Edges edges;
    };

    Hit hitTest(const QPointF &pos) const;
    void hold(const Hit &hit);
    void release();

    QPointer<KWin::Window> m_window;
    Qt::Edges m_edges;
    bool m_intercepting = false;
};

}
