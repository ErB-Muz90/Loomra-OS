/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input_event_spy.h>
#include <plugin.h>

#include <KConfigWatcher>

#include <QPointF>
#include <QPointer>
#include <QTimer>

#include <array>
#include <memory>

class QQmlEngine;
class QQuickWindow;

namespace KWin
{
class Output;
}

namespace WildOS
{

// Hot corners and edges from Settings > Multitasking. KWin's own screen corners
// cannot ask for a key to be held, wait for the pointer to rest without
// pushing it back, or wait for the pointer to leave before firing again, so
// Loomra OS watches the corners itself and keeps KWin's corner actions off.
//
// Settings writes wildosrc [HotCorners]: TopLeft, TopRight, BottomLeft,
// BottomRight, TopEdge, BottomEdge, LeftEdge and RightEdge hold an action,
// the same names with "Key" after them the key to hold, Delay the rest in
// milliseconds and SkipFullScreen whether a full screen app or game in
// front turns them off. Changes apply at once.
//
// Only the outer corners and edges of the whole desktop count: a part that
// touches another screen is a way across. An edge leaves out the stretch
// near each end, which belongs to the corner, and fires only while the
// pointer keeps pushing against it: the bottom edge is where the taskbar's
// buttons are, and a pointer resting on one must not set it off.
//
// Nothing here records where the pointer went or what was pressed.
class HotCorners : public KWin::Plugin, public KWin::InputEventSpy
{
    Q_OBJECT

public:
    HotCorners();
    ~HotCorners() override;

    void pointerMotion(KWin::PointerMotionEvent *event) override;

private:
    // The four corners first, then the edges.
    enum Place {
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        TopEdge,
        BottomEdge,
        LeftEdge,
        RightEdge,
        PlaceCount,
    };

    struct Setting {
        QString action;
        Qt::KeyboardModifiers key = Qt::NoModifier;
    };

    struct Spot {
        Place place = TopLeft;
        // A corner's point, or the middle of an edge's stretch.
        QPointF point;
        // An edge's stretch along it, from and to, in the coordinate that
        // runs along the edge.
        qreal from = 0;
        qreal to = 0;
        QPointer<KWin::Output> output;
    };

    static bool isEdge(Place place)
    {
        return place >= TopEdge;
    }

    void readConfig();
    void migrate();
    void keepKWinCornersOff();
    void updateSpots();

    void pointerMoved(const QPointF &pos);
    bool within(const Spot &spot, const QPointF &pos, qreal reach) const;
    void evaluate();
    bool blocked(const Spot &spot) const;
    bool keyHeld(Place place) const;
    void fire();
    void run(const QString &action, const Spot &spot);

    void invokeShortcut(const QString &component, const QString &name);
    void askShell(const QString &method, const QPointF &point);
    void lock();
    void startScreenSaver();
    void turnScreenOff();
    void toggleKeepAwake(const Spot &spot);
    void applyKeepAwake(bool on);
    void toggleDoNotDisturb(const Spot &spot);
    // Takes the untranslated text: the translations come with WildOS.UI,
    // which KWin loads only once the toast is first created.
    void showToast(const char *text, const Spot &spot);

    KConfigWatcher::Ptr m_watcher;
    std::array<Setting, PlaceCount> m_settings;
    int m_delay = 150;
    bool m_skipFullScreen = true;

    QList<Spot> m_spots;
    int m_current = -1;
    QPointF m_pointer;
    // Set once a corner or edge has fired, until the pointer has moved away
    // from it.
    bool m_fired = false;
    Spot m_firedSpot;
    QTimer m_dwell;
    // The edge under the pointer: when it got there and how far it has
    // pushed against it since.
    qint64 m_arrived = 0;
    qreal m_push = 0;
    // The move that brought the pointer to the edge, which is not a push.
    bool m_arriving = false;
    QTimer m_screenOff;

    bool m_keepAwake = false;
    bool m_policyPending = false;
    bool m_screenSaverPending = false;
    uint m_policyCookie = 0;
    uint m_screenSaverCookie = 0;

    std::unique_ptr<QQmlEngine> m_engine;
    std::unique_ptr<QQuickWindow> m_toast;
};

}
