/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "layout.h"

#include <effect/effect.h>
#include <effect/effectwindow.h>
#include <input.h>

#include <QElapsedTimer>
#include <QEasingCurve>
#include <QHash>
#include <QPointer>
#include <QTimer>

#include <chrono>
#include <map>
#include <memory>
#include <optional>

class QAction;
class QQmlEngine;
class QQuickWindow;

namespace KWin
{
class Output;
class VirtualDesktop;
class Window;
}

namespace WildOS
{

class DockedBus;

// Docked windows (Settings > System > Multitasking > Windows): windows fill
// the screen side by side in tab rows, and any row can become a group that
// sits in the layout like one window and can be stepped into.
//
// One effect does it all because two parts of it must paint: a group shows
// its windows live at reduced size, and stepping in zooms that picture until
// it fills the screen. The rest (the tree, placing the real windows, input
// on the gaps, the keys) needs KWin's own window API, which the effect has
// through libkwin like the other Loomra OS effects. Tab rows are internal QML
// windows so they draw with WildOS.UI and take the pointer the usual way.
class DockedEffect : public KWin::Effect, public KWin::InputEventFilter
{
    Q_OBJECT

public:
    DockedEffect();
    ~DockedEffect() override;

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(KWin::ScreenPrePaintData &data, std::chrono::milliseconds presentTime) override;
    void postPaintScreen() override;
    void prePaintWindow(KWin::EffectWindow *w, KWin::WindowPrePaintData &data, std::chrono::milliseconds presentTime) override;
    void paintWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, KWin::EffectWindow *w, int mask, QRegion region,
                     KWin::WindowPaintData &data) override;
    bool isActive() const override;
    int requestedEffectChainPosition() const override;
    bool blocksDirectScanout() const override;

    bool pointerMotion(KWin::PointerMotionEvent *event) override;
    bool pointerButton(KWin::PointerButtonEvent *event) override;
    bool keyboardKey(KWin::KeyboardKeyEvent *event) override;

    // From the tab rows.
    Q_INVOKABLE void activateTab(const QString &entryId);
    Q_INVOKABLE void closeTab(const QString &entryId);
    Q_INVOKABLE void beginDrag(const QString &entryId);
    Q_INVOKABLE void groupRow(const QString &stackId);
    Q_INVOKABLE void ungroupRow(const QString &stackId);
    Q_INVOKABLE void stepIntoRow(const QString &stackId);
    Q_INVOKABLE void useRow(const QString &stackId);
    Q_INVOKABLE void toggleAlone(const QString &stackId);
    Q_INVOKABLE void floatEntry(const QString &entryId);

    // From the taskbar's trail and the keys.
    void stepIn();
    void stepOut();
    void stepTo(const QString &outputName, int depth);
    void setTrailGeometry(const QString &outputName, const QSizeF &panelSize, const QList<QPair<QRectF, int>> &rects);
    QVariantMap trails() const;

Q_SIGNALS:
    void trailsChanged();
    void trailHot(const QString &outputName, int index);

private:
    struct Affine
    {
        qreal scale = 1;
        QPointF offset;
        QPointF map(const QPointF &p) const
        {
            return p * scale + offset;
        }
        QRectF map(const QRectF &r) const
        {
            return QRectF(map(r.topLeft()), r.size() * scale);
        }
        // This transform after inner.
        Affine after(const Affine &inner) const
        {
            return {scale * inner.scale, map(inner.offset)};
        }
        bool identity() const
        {
            return qFuzzyCompare(scale, 1.0) && offset.isNull();
        }
    };

    struct Placement
    {
        Affine affine;
        QRectF clip;
    };

    struct PaneDraw
    {
        Affine desktop;
        QRectF picture;
        QPointer<KWin::Output> output;
    };

    // A real window in the layout.
    struct Tracked
    {
        QPointer<KWin::Window> window;
        QString entryId;
        QString rootId;
        QRectF floating;
        bool noBorder = false;
        int maximize = 0;
        // Placed as a new window, not into a saved place.
        bool fresh = false;
    };

    // One window's picture gliding from one rectangle to another while its
    // real size changes once, underneath: the app is asked for its new size
    // at the start and its picture is stretched to fit until the glide ends.
    struct Motion
    {
        QRectF from;
        QRectF to;
        qreal opacityFrom = 1;
        qreal opacityTo = 1;
        std::chrono::milliseconds start{-1};
        int duration = 0;
        // A preview (a drag over a drop target): it stays at its end until
        // the drag moves on, rather than handing back to the real window.
        bool hold = false;
    };

    // A floating window being moved by its title bar, which docks where it
    // is let go when that is over a drop target.
    struct FloatDrag
    {
        QPointer<KWin::Window> window;
        Docked::Model::Hit hit;
        QPointF pos;
    };

    // The tab row of one stack.
    struct Frame
    {
        QString stackId;
        QString rootId;
        QQuickWindow *view = nullptr;
        QPointer<KWin::Window> window;
        QRectF rect;
        bool tall = false;
        QVariantMap model;
    };

    struct Drag
    {
        QString entryId;
        QString title;
        QString iconUrl;
        Docked::Model::Hit hit;
        QPointF pos;
        int hotCrumb = -1;
        // The size the window floats at if it is let go away from any target.
        QSizeF floatSize;
    };

    struct Resize
    {
        Docked::Gutter gutter;
        QPointF start;
        double before = 0;
        double after = 0;
    };

    struct Zoom
    {
        bool running = false;
        QString rootId;
        std::chrono::milliseconds start{-1};
        Affine from;
        Affine to;
        QStringList finalPath;
        qreal progress = 0;
    };

    struct Tree
    {
        QString rootId;
        QPointer<KWin::VirtualDesktop> desktop;
        QPointer<KWin::Output> output;
        QStringList path;
        // A row filling the room by itself (a double click on its title).
        QString alone;
    };

    // Which windows join the layout and which stay floating; see the
    // comment at the definition.
    bool dockable(KWin::Window *window) const;
    QString treeKey(KWin::VirtualDesktop *desktop, KWin::Output *output) const;
    Tree *treeFor(KWin::VirtualDesktop *desktop, KWin::Output *output, bool create);
    Tree *treeOf(const QString &rootId);
    Tree *activeTree();
    Tree *treeAt(const QPointF &pos);
    QRectF workArea(const Tree &tree) const;
    double gap() const;
    QString focusLevel(const Tree &tree) const;
    QString appIdOf(KWin::Window *window) const;

    void windowAdded(KWin::Window *window);
    void windowRemoved(KWin::Window *window);
    void windowActivated(KWin::Window *window);
    void watch(KWin::Window *window);
    void dock(KWin::Window *window);
    void undock(KWin::Window *window, bool restoreGeometry);
    void recheck(KWin::Window *window);
    void reclaim(KWin::Window *window);

    // Puts every window and tab row where the layout says, shows the
    // levels in view and hides the rest.
    void relayout();
    void scheduleRelayout();
    void checkWorkAreas();
    void placeLevel(Tree &tree, const QString &levelId, QList<KWin::Window *> &show, QList<KWin::Window *> &hide, QSet<QString> &frames);
    // The level's layout as it is shown: one row alone, or all of them.
    Docked::LevelLayout layoutOf(const Tree &tree, const QString &levelId) const;
    Docked::LevelLayout layoutOf(const Docked::Model &model, const Tree &tree, const QString &levelId) const;
    void syncFrame(Tree &tree, const QString &levelId, const Docked::StackPlace &place, bool current, QList<KWin::Window *> &show,
                   QList<KWin::Window *> &hide, QSet<QString> &frames);
    void destroyFrame(Frame &frame);
    void releaseRef(KWin::Window *window);
    QStringList keptGroups() const;
    void ensureEngine();
    Frame *frameFor(const QString &stackId, const QString &rootId);
    QVariantMap frameModel(const QString &stackId) const;
    void restack();
    void updateVisibleRefs();
    void computePlacements();
    void visitPainted(const Tree &tree, const QString &levelId, const Affine &affine, const QRectF &clip, QSet<KWin::EffectWindow *> *painted);
    QSet<KWin::EffectWindow *> paintedWindows();
    Affine paneTransform(const Tree &tree, const QRectF &body) const;
    Affine levelChain(const Tree &tree, const QString &levelId) const;
    Affine camera(const Tree &tree, const QString &levelId) const;
    QList<KWin::Window *> windowsOfLevel(const QString &levelId, bool shownOnly) const;
    void forEachLevel(const QString &levelId, const std::function<void(const QString &)> &visit) const;
    KWin::EffectWindow *desktopWindow(KWin::Output *output) const;

    void setPath(Tree &tree, const QStringList &path, bool animate);
    void finishZoom();
    void focusLevelWindow(Tree &tree);
    void navigateTo(KWin::Window *window);

    Tracked *trackedOf(KWin::Window *window);
    KWin::Window *windowOf(const QString &entryId) const;
    QString iconUrl(const QString &entryId) const;
    QString titleOf(const QString &entryId) const;

    void updateDrag(const QPointF &pos);
    void finishDrag(bool drop);
    Docked::Model::Hit hitAt(const QPointF &pos, const QString &draggedId);
    void updateFloatDrag(const QPointF &pos);
    void finishFloatDrag();
    void dockAt(KWin::Window *window, const Docked::Model::Hit &hit);
    void floatAt(KWin::Window *window, const QRectF &rect);
    void toggleFloating();

    // The glides.
    QRectF shownRect(KWin::EffectWindow *w) const;
    void glide(KWin::EffectWindow *w, const QRectF &to, bool hold, int ms = -1, qreal opacity = 1);
    // From where it was seen before a change that has already moved it.
    void glideFrom(KWin::EffectWindow *w, const QRectF &from, const QRectF &to);
    void showPreview();
    void endPreview();
    int layoutMs() const;
    void setDwell(const QString &key, int ms, std::function<void()> action);
    void clearDwell();
    std::optional<Docked::Gutter> gutterAt(const QPointF &pos);
    int trailIndexAt(KWin::Output *output, const QPointF &pos) const;
    void setOverrideCursor(Qt::CursorShape shape);
    void clearOverrideCursor();
    void showOverlay(KWin::Output *output);
    void hideOverlay();
    void updateOverlay();

    void runPendingStep();
    void takeOverActions();
    void giveBackActions();
    void save();
    void scheduleSave();
    void load();
    void sessionStateChanged();
    void emitTrails();

    Docked::Model m_model;
    std::map<QString, Tree> m_trees;
    std::map<KWin::Window *, Tracked> m_docked;
    std::map<KWin::Window *, QList<QMetaObject::Connection>> m_watched;
    std::map<QString, Frame> m_frames;
    std::map<KWin::EffectWindow *, std::unique_ptr<KWin::EffectWindowVisibleRef>> m_visibleRefs;
    QSet<KWin::EffectWindow *> m_damageWatched;
    QHash<KWin::EffectWindow *, Placement> m_placements;
    QHash<KWin::EffectWindow *, PaneDraw> m_panes;
    QHash<KWin::EffectWindow *, Motion> m_motions;
    // Where each window and tab row is put by the last layout.
    QHash<KWin::EffectWindow *, QRectF> m_targets;
    std::chrono::milliseconds m_lastPresent{0};
    // While a gap is dragged the two sides follow the pointer at once.
    bool m_instant = false;
    // The docked windows are in front of the floating ones (one of them was
    // used last), or behind them.
    bool m_dockedInFront = true;
    std::optional<FloatDrag> m_floatDrag;
    // A tab drop waits for the pointer to rest on the middle of a window.
    QString m_tabReady;
    std::unique_ptr<QAction> m_toggleAction;
    QVariantMap m_sentTrails;
    // Each layout's room when it was last laid out.
    QHash<QString, QRectF> m_workAreas;
    bool m_gaps = true;
    bool m_applying = false;
    bool m_restacking = false;
    bool m_quitting = false;
    bool m_loaded = false;

    std::unique_ptr<QQmlEngine> m_engine;
    QQuickWindow *m_overlay = nullptr;
    QPointer<KWin::Output> m_overlayOutput;

    std::optional<Drag> m_drag;
    std::optional<Resize> m_resize;
    std::optional<Docked::Gutter> m_hoverGutter;
    bool m_cursorOverridden = false;
    QTimer m_dwell;
    QString m_dwellKey;
    std::function<void()> m_dwellAction;
    bool m_swallowKeyRelease = false;
    Qt::Key m_swallowedKey = Qt::Key_unknown;
    // +1 Super + Page Down (in), -1 Super + Page Up (out), 0 none.
    int m_pendingStep = 0;
    QList<QPointer<QAction>> m_takenActions;

    Zoom m_zoom;
    QEasingCurve m_easing;

    QTimer m_relayoutTimer;
    QTimer m_resizeTimer;
    QTimer m_saveTimer;
    QTimer m_restoreTimer;

    struct TrailGeometry
    {
        QSizeF panelSize;
        // Each button and the level it goes to.
        QList<QPair<QRectF, int>> rects;
    };
    QHash<QString, TrailGeometry> m_trailGeometry;

    std::unique_ptr<DockedBus> m_bus;
};

}
