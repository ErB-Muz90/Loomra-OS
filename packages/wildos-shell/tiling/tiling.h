/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "arrange.h"

#include <input.h>
#include <plugin.h>

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QTimer>

#include <map>
#include <memory>

class QAction;

namespace KWin
{
class Output;
class VirtualDesktop;
class Window;
}

namespace WildOS
{

class LoadingWindows;
class TilingBus;

// Arrange windows automatically (Settings > Multitasking): each desktop on
// each screen can have a layout, and the windows on it fill the screen in
// that layout without overlapping. Off everywhere until a layout is chosen.
//
// A plugin rather than an effect: nothing here paints. Windows are placed
// with KWin's ordinary moveResize, so the snap glide and rounded corners
// treat them as they treat any window.
class Tiling : public KWin::Plugin, public KWin::InputEventFilter
{
    Q_OBJECT

public:
    Tiling();
    ~Tiling() override;

    // For the D-Bus interface. An area is one desktop on one screen.
    QString activeLayout() const;
    QStringList enabledLayouts() const;
    void setActiveLayout(const QString &kind, bool announce);
    void cycleLayout();
    QString layoutFor(const QString &desktopId, const QString &outputName) const;
    void setLayoutFor(const QString &desktopId, const QString &outputName, const QString &kind);
    void toggleFloat();
    // For the gesture effect (see stripsProperty in tiling.cpp).
    Q_INVOKABLE void stepStrip(int direction);
    // Windows key with the mouse wheel over a scrolling strip.
    bool pointerAxis(KWin::PointerAxisEvent *event) override;
    void floatWindow(const QString &windowId);
    void arrangeWith(const QString &windowId, const QString &kind);

Q_SIGNALS:
    void layoutChanged(const QString &kind);
    void enabledLayoutsChanged(const QStringList &kinds);
    // Any desktop on any screen changed layout.
    void layoutsChanged();

private Q_SLOTS:
    void scheduleSync();

private:
    struct Area {
        QString key;
        Arrange::Kind kind = Arrange::Kind::Off;
        // The layout it had last, for turning it back on.
        Arrange::Kind last = Arrange::Kind::Off;
        Arrange::Params params;
        // Every window that belongs, in layout order, including ones that
        // keep their place while minimised, maximised or full screen.
        QList<QPointer<KWin::Window>> order;
        // Columns layout: the column of each place in order. Places keep
        // their columns when windows change places.
        QList<int> columns;
        // The scrolling strip: its columns (one per place in order, kept the
        // same way), their widths and where the view is. Kept up whatever
        // the layout, so switching to the strip finds every window a column.
        Arrange::Strip strip;
    };

    struct Tracked {
        // Where the window was before it joined, for when it leaves.
        QRectF floating;
        QString area;
        // Set by the float key: stays out until the key is pressed again.
        bool floated = false;
        // The place last asked for, so an app that keeps a different size
        // (a minimum it needs) is not asked again and again.
        QRectF requested;
        // Its place in the layout, kept while something else moves it.
        QRectF slot;
        bool moving = false;
        // Off the view of a scrolling strip, parked below every screen.
        bool parked = false;
        // wildos-rdp has been asked whether it is a loading window.
        bool askedLoading = false;
        QList<QMetaObject::Connection> connections;
    };

    using Kind = Arrange::Kind;

    void loadConfig();
    void saveLayouts();
    void watch(KWin::Window *window);
    void forget(KWin::Window *window);
    void askLoading(KWin::Window *window);
    bool tileable(KWin::Window *window) const;
    bool takesPart(KWin::Window *window) const;
    QString areaKey(const KWin::VirtualDesktop *desktop, const KWin::Output *output) const;
    QString areaKeyOf(KWin::Window *window) const;
    QString activeAreaKey() const;
    Area &area(const QString &key);
    KWin::Output *outputOf(const QString &key) const;
    KWin::VirtualDesktop *desktopOf(const QString &key) const;
    QRectF roomOf(const QString &key) const;
    bool dockedOn() const;

    void sync();
    void join(KWin::Window *window, const QString &key, int index = -1);
    void leave(KWin::Window *window, bool restore);
    void relayout(const QString &key);
    void relayoutAll();
    QList<KWin::Window *> partakers(const Area &area) const;
    QRectF slotOf(KWin::Window *window) const;
    KWin::Window *partakerAt(const QPointF &pos, KWin::Window *except) const;

    void moveFinished(KWin::Window *window);
    void resizeFinished(KWin::Window *window);
    void quickTiled(KWin::Window *window);
    void swapWith(KWin::Window *window, int direction);
    void focusNeighbour(int direction);
    void makeMain();
    void growMain(double step);
    void announce(Kind kind);
    void resumeEdgeSnap();
    bool toRow(KWin::Window *window, int direction);
    void publishStrips();
    bool stripVertical(const QRectF &room) const;
    // The scrolling strip.
    Arrange::Strip shownStrip(const Area &a, QList<KWin::Window *> *windows) const;
    void placeStrip(Area &a, const QRectF &room);
    void showInStrip(Area &a, KWin::Window *window, bool centre = false);
    void dropInStrip(Area &a, KWin::Window *window, KWin::Window *target, const QPointF &pos);
    void activeChanged();
    QAction *addAction(const QString &name, const QString &text, const QKeySequence &key);

    std::map<QString, Area> m_areas;
    QHash<KWin::Window *, Tracked> m_tracked;
    QStringList m_floatApps;
    QList<Kind> m_enabled;
    bool m_gaps = true;
    bool m_applying = false;
    bool m_wasDocked = false;
    bool m_edgeSnapPaused = false;
    QPointer<KWin::Window> m_dropped;
    // Wheel steps not yet turned into a column (a touchpad sends small ones).
    int m_wheel = 0;
    QString m_lastActive;
    QTimer m_syncTimer;
    std::unique_ptr<TilingBus> m_bus;
    LoadingWindows *m_loading = nullptr;
    std::vector<std::unique_ptr<QAction>> m_actions;
};

}
