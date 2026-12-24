/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "tiling.h"
#include "loadingwindows.h"
#include "tilingbus.h"

#include <core/output.h>
#include <effect/effecthandler.h>
#include <input.h>
#include <input_event.h>
#include <main.h>
#include <options.h>
#include <pointer_input.h>
#include <virtualdesktops.h>
#include <window.h>
#include <workspace.h>

#include <KConfigGroup>
#include <KGlobalAccel>
#include <KSharedConfig>

#include <QAction>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QLocale>
#include <QTranslator>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace WildOS
{

namespace
{

const QString configGroup = QStringLiteral("WildOS Tiling");
const QString layoutsGroup = QStringLiteral("WildOS Tiling Layouts");
const QString ratiosGroup = QStringLiteral("WildOS Tiling Ratios");
const QString lastGroup = QStringLiteral("WildOS Tiling Last");
const QString busPath = QStringLiteral("/Tiling");
// Read by wildos-shell's gesture effect, also inside KWin: the scrolling
// strips (desktop id|output name), and this object, whose stepStrip() three
// fingers sideways call on them.
const char *stripsProperty = "wildosStrips";
// The strips among them that run up and down, which three fingers up and
// down go along instead.
const char *verticalStripsProperty = "wildosVerticalStrips";
const char *tilingProperty = "wildosTiling";

constexpr double gapOn = 8;
constexpr double gapOff = 2;
// How much one press of the grow and shrink keys moves the main column.
constexpr double ratioStep = 0.05;

// The same surfaces Docked windows leaves alone: the shell, the sign-out
// screen, password and permission prompts, the screenshot tool, the
// clipboard panel and the edge widgets.
bool shellApp(const QString &id)
{
    static const QStringList ids = {
        QStringLiteral("plasmashell"),
        QStringLiteral("org.kde.plasmashell"),
        QStringLiteral("org.kde.krunner"),
        QStringLiteral("krunner"),
        QStringLiteral("ksmserver-logout-greeter"),
        QStringLiteral("org.kde.ksmserver"),
        QStringLiteral("org.kde.polkit-kde-authentication-agent-1"),
        QStringLiteral("polkit-kde-authentication-agent-1"),
        QStringLiteral("org.kde.kwin.killer"),
        QStringLiteral("org.kde.xwaylandvideobridge"),
        QStringLiteral("xwaylandvideobridge"),
        QStringLiteral("org.wildos.security"),
        QStringLiteral("wildos-dialogs"),
        QStringLiteral("org.wildos.screenshot"),
        QStringLiteral("org.wildos.clipboard"),
        QStringLiteral("org.wildos.edgewidgets"),
        QStringLiteral("org.wildos.portal"),
    };
    return ids.contains(id);
}

QString appIdOf(KWin::Window *window)
{
    const QString desktop = window->desktopFileName();
    return desktop.isEmpty() ? window->resourceClass() : desktop;
}

}

Tiling::Tiling()
    : KWin::InputEventFilter(KWin::InputFilterOrder::WindowAction)
{
    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(0);
    connect(&m_syncTimer, &QTimer::timeout, this, &Tiling::sync);

    // KWin has Loomra OS's translations only once something in it imports
    // WildOS.UI, and the layout names show in the on-screen message.
    auto *translator = new QTranslator(this);
    if (translator->load(QLocale(), QStringLiteral("wildos-shell"), QStringLiteral("_"), QStringLiteral("/usr/share/wildos/translations"))) {
        QCoreApplication::installTranslator(translator);
    } else {
        delete translator;
    }

    loadConfig();

    m_loading = new LoadingWindows(QDBusConnection::sessionBus(), this);
    connect(m_loading, &LoadingWindows::changed, this, &Tiling::scheduleSync);

    KWin::Workspace *ws = KWin::workspace();
    connect(ws, &KWin::Workspace::windowAdded, this, [this](KWin::Window *window) {
        watch(window);
        scheduleSync();
    });
    connect(ws, &KWin::Workspace::windowRemoved, this, [this](KWin::Window *window) {
        forget(window);
        scheduleSync();
    });
    connect(ws, &KWin::Workspace::outputsChanged, this, &Tiling::scheduleSync);
    connect(ws, &KWin::Workspace::currentDesktopChanged, this, &Tiling::activeChanged);
    connect(ws, &KWin::Workspace::windowActivated, this, &Tiling::activeChanged);
    // A strip slides to the window in use, however it was chosen (a click,
    // Alt+Tab, the taskbar, the keys).
    connect(ws, &KWin::Workspace::windowActivated, this, [this](KWin::Window *window) {
        if (!window || !takesPart(window)) {
            return;
        }
        Area &a = area(m_tracked[window].area);
        if (a.kind == Kind::Emerge) {
            const double before = a.strip.offset;
            showInStrip(a, window);
            if (!qFuzzyCompare(1 + before, 1 + a.strip.offset)) {
                relayout(a.key);
            }
        }
    });
    // The room a layout has changes with everything that reserves an edge
    // (the taskbar's size, place and hiding, edge widgets windows stop at).
    // KWin works it out in a rearrange and has no signal after one, so the
    // windows are placed again just after one starts.
    connect(ws, &KWin::Workspace::aboutToRearrange, this, [this] {
        QTimer::singleShot(0, this, &Tiling::relayoutAll);
    });
    connect(ws, &KWin::Workspace::configChanged, this, [this] {
        loadConfig();
        scheduleSync();
    });
    // Docked windows arranges windows its own way; while it is on, this
    // stands aside.
    // effectsChanged is not public API in KWin 6.3, so it is joined by name.
    if (KWin::effects) {
        connect(KWin::effects, SIGNAL(effectsChanged()), this, SLOT(scheduleSync()));
    }

    m_bus = std::make_unique<TilingBus>(this);
    QDBusConnection::sessionBus().registerObject(busPath, m_bus.get(),
                                                 QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals);

    addAction(QStringLiteral("Loomra OS tiling next layout"), QCoreApplication::translate("Tiling", "Arrange the desktop in the next layout"),
              Qt::META | Qt::SHIFT | Qt::Key_Space);
    connect(m_actions.back().get(), &QAction::triggered, this, &Tiling::cycleLayout);
    addAction(QStringLiteral("Loomra OS tiling float"), QCoreApplication::translate("Tiling", "Take the window out of the layout, or put it back"),
              Qt::META | Qt::SHIFT | Qt::Key_F);
    connect(m_actions.back().get(), &QAction::triggered, this, &Tiling::toggleFloat);
    addAction(QStringLiteral("Loomra OS tiling make main"), QCoreApplication::translate("Tiling", "Make the window the main one in the layout"),
              Qt::META | Qt::SHIFT | Qt::Key_Return);
    connect(m_actions.back().get(), &QAction::triggered, this, &Tiling::makeMain);
    addAction(QStringLiteral("Loomra OS tiling focus left"), QCoreApplication::translate("Tiling", "Go to the window on the left in the layout"),
              Qt::META | Qt::ALT | Qt::Key_Left);
    connect(m_actions.back().get(), &QAction::triggered, this, [this] {
        focusNeighbour(-1);
    });
    addAction(QStringLiteral("Loomra OS tiling focus right"), QCoreApplication::translate("Tiling", "Go to the window on the right in the layout"),
              Qt::META | Qt::ALT | Qt::Key_Right);
    connect(m_actions.back().get(), &QAction::triggered, this, [this] {
        focusNeighbour(1);
    });
    addAction(QStringLiteral("Loomra OS tiling grow main"), QCoreApplication::translate("Tiling", "Make the main part of the layout wider"),
              Qt::META | Qt::CTRL | Qt::SHIFT | Qt::Key_Right);
    connect(m_actions.back().get(), &QAction::triggered, this, [this] {
        growMain(ratioStep);
    });
    addAction(QStringLiteral("Loomra OS tiling shrink main"), QCoreApplication::translate("Tiling", "Make the main part of the layout narrower"),
              Qt::META | Qt::CTRL | Qt::SHIFT | Qt::Key_Left);
    connect(m_actions.back().get(), &QAction::triggered, this, [this] {
        growMain(-ratioStep);
    });

    KWin::input()->installInputEventFilter(this);
    ws->setProperty(tilingProperty, QVariant::fromValue<QObject *>(this));

    for (KWin::Window *window : ws->windows()) {
        watch(window);
    }
    sync();
}

Tiling::~Tiling()
{
    resumeEdgeSnap();
    if (KWin::workspace()) {
        KWin::workspace()->setProperty(tilingProperty, QVariant());
        KWin::workspace()->setProperty(stripsProperty, QVariant());
        KWin::workspace()->setProperty(verticalStripsProperty, QVariant());
    }
    if (KWin::input()) {
        KWin::input()->uninstallInputEventFilter(this);
    }
    QDBusConnection::sessionBus().unregisterObject(busPath);
    // Unloaded in a running session (not at sign-out): windows go back to
    // where they were before they joined a layout.
    const bool leaving = KWin::kwinApp()->isTerminating() || QCoreApplication::closingDown();
    const auto windows = m_tracked.keys();
    for (KWin::Window *window : windows) {
        if (!leaving && !m_tracked[window].area.isEmpty()) {
            leave(window, true);
        }
        for (const auto &c : std::as_const(m_tracked[window].connections)) {
            disconnect(c);
        }
    }
}

QAction *Tiling::addAction(const QString &name, const QString &text, const QKeySequence &key)
{
    auto action = std::make_unique<QAction>();
    action->setObjectName(name);
    action->setText(text);
    KGlobalAccel::self()->setDefaultShortcut(action.get(), {key});
    KGlobalAccel::self()->setShortcut(action.get(), {key});
    m_actions.push_back(std::move(action));
    return m_actions.back().get();
}

void Tiling::loadConfig()
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    config->reparseConfiguration();
    const KConfigGroup general = config->group(configGroup);
    m_gaps = general.readEntry("Gaps", true);

    m_floatApps = general.readEntry("FloatApps", QStringList());
    const QList<Kind> previous = m_enabled;
    m_enabled.clear();
    for (const QString &name : general.readEntry("EnabledLayouts", QStringList())) {
        bool ok = false;
        const Kind kind = Arrange::kindFromName(name, &ok);
        if (ok && kind != Kind::Off && !m_enabled.contains(kind)) {
            m_enabled.append(kind);
        }
    }
    if (m_enabled.isEmpty()) {
        m_enabled = Arrange::layoutKinds();
    }

    const KConfigGroup layouts = config->group(layoutsGroup);
    const KConfigGroup ratios = config->group(ratiosGroup);
    const double gap = m_gaps ? gapOn : gapOff;
    const KConfigGroup last = config->group(lastGroup);
    for (const QString &key : layouts.keyList() + last.keyList()) {
        area(key);
    }
    bool kindsChanged = false;
    for (auto &[key, a] : m_areas) {
        a.last = Arrange::kindFromName(last.readEntry(key, QString()));
        const Kind kind = Arrange::kindFromName(layouts.readEntry(key, QString()));
        kindsChanged = kindsChanged || kind != a.kind;
        if (kind == Kind::Off && a.kind != Kind::Off) {
            const auto order = a.order;
            for (const auto &window : order) {
                if (window) {
                    leave(window, true);
                }
            }
        }
        a.kind = kind;
    }
    for (auto &[key, a] : m_areas) {
        const QList<double> r = ratios.readEntry(key, QList<double>());
        if (r.size() == 2) {
            a.params.mainRatio = std::clamp(r[0], Arrange::minRatio, Arrange::maxRatio);
            a.params.centreRatio = std::clamp(r[1], Arrange::minRatio, Arrange::maxRatio);
        }
        a.params.outerGap = gap;
        a.params.innerGap = gap;
    }
    if (previous != m_enabled && m_bus) {
        Q_EMIT enabledLayoutsChanged(enabledLayouts());
    }
    if (kindsChanged && m_bus) {
        Q_EMIT layoutsChanged();
    }
}

void Tiling::saveLayouts()
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    KConfigGroup layouts = config->group(layoutsGroup);
    KConfigGroup ratios = config->group(ratiosGroup);
    KConfigGroup last = config->group(lastGroup);
    for (const auto &[key, a] : m_areas) {
        if (a.last != Kind::Off) {
            last.writeEntry(key, Arrange::kindName(a.last));
        }
        if (a.kind == Kind::Off) {
            layouts.deleteEntry(key);
        } else {
            layouts.writeEntry(key, Arrange::kindName(a.kind));
        }
        if (qFuzzyCompare(a.params.mainRatio, Arrange::Params().mainRatio) && qFuzzyCompare(a.params.centreRatio, Arrange::Params().centreRatio)) {
            ratios.deleteEntry(key);
        } else {
            ratios.writeEntry(key, QList<double>{a.params.mainRatio, a.params.centreRatio});
        }
    }
    config->sync();
}

void Tiling::watch(KWin::Window *window)
{
    if (!window || m_tracked.contains(window) || window->isDeleted() || window->isInternal() || window->isUnmanaged() || !window->isClient()) {
        return;
    }
    Tracked &tracked = m_tracked[window];
    auto changed = [this] {
        scheduleSync();
    };
    auto &c = tracked.connections;
    c << connect(window, &KWin::Window::desktopsChanged, this, changed);
    c << connect(window, &KWin::Window::outputChanged, this, changed);
    c << connect(window, &KWin::Window::minimizedChanged, this, changed);
    c << connect(window, &KWin::Window::fullScreenChanged, this, changed);
    c << connect(window, &KWin::Window::maximizedChanged, this, changed);
    c << connect(window, &KWin::Window::keepAboveChanged, this, changed);
    c << connect(window, &KWin::Window::keepBelowChanged, this, changed);
    c << connect(window, &KWin::Window::skipTaskbarChanged, this, changed);
    c << connect(window, &KWin::Window::transientChanged, this, changed);
    c << connect(window, &KWin::Window::modalChanged, this, changed);
    c << connect(window, &KWin::Window::desktopFileNameChanged, this, [this, window] {
        askLoading(window);
        scheduleSync();
    });
    c << connect(window, &KWin::Window::windowClassChanged, this, changed);
    // Sent when a window's smallest or largest size changes, which is how a
    // fixed-size window becomes resizable.
    c << connect(window, &KWin::Window::maximizeableChanged, this, changed);
    c << connect(window, &KWin::Window::quickTileModeChanged, this, [this, window] {
        quickTiled(window);
    });
    // Whether it is a move or a resize is read as it starts: by the time it
    // finishes, KWin has already ended it.
    c << connect(window, &KWin::Window::interactiveMoveResizeStarted, this, [this, window] {
        Tracked &t = m_tracked[window];
        t.moving = window->isInteractiveMove();
        // A window of a layout dragged to a screen edge goes to that end of
        // the layout when it is let go, so KWin's own edge snap (and its
        // outline) waits until the drag ends.
        if (t.moving && !t.area.isEmpty() && KWin::options->electricBorderTiling()) {
            KWin::options->setElectricBorderTiling(false);
            m_edgeSnapPaused = true;
        }
    });
    c << connect(window, &KWin::Window::interactiveMoveResizeFinished, this, [this, window] {
        resumeEdgeSnap();
        if (m_tracked[window].moving) {
            moveFinished(window);
        } else {
            resizeFinished(window);
        }
    });
    // Something other than a layout moved a window that has a place (KWin
    // placing it again, an X11 app moving itself): it goes back. A change of
    // size alone is the app keeping a size it needs, and is left.
    c << connect(window, &KWin::Window::frameGeometryChanged, this, [this, window](const QRectF &old) {
        if (m_applying || (window->isInteractiveMove() || window->isInteractiveResize()) || !takesPart(window)) {
            return;
        }
        Tracked &t = m_tracked[window];
        if (window->frameGeometry().topLeft() != old.topLeft() && window->frameGeometry().topLeft() != t.requested.topLeft()) {
            t.requested = QRectF();
            scheduleSync();
        }
    });
    askLoading(window);
}

// Asked once, as soon as the window shows as a Windows app: asking again
// later would take a window out of its layout while the answer comes.
void Tiling::askLoading(KWin::Window *window)
{
    const auto it = m_tracked.find(window);
    if (it == m_tracked.end() || it->askedLoading || !it->area.isEmpty() || !LoadingWindows::windowsApp(appIdOf(window))) {
        return;
    }
    it->askedLoading = true;
    const QRectF g = window->frameGeometry();
    m_loading->ask(window, appIdOf(window), QSize(qRound(g.width()), qRound(g.height())));
}

void Tiling::resumeEdgeSnap()
{
    if (m_edgeSnapPaused) {
        m_edgeSnapPaused = false;
        KWin::options->setElectricBorderTiling(true);
    }
}

void Tiling::forget(KWin::Window *window)
{
    const auto it = m_tracked.find(window);
    if (it == m_tracked.end()) {
        return;
    }
    // Closed while being dragged.
    if (it->moving && (window->isInteractiveMove() || window->isInteractiveResize())) {
        resumeEdgeSnap();
    }
    for (const auto &c : std::as_const(it->connections)) {
        disconnect(c);
    }
    m_loading->forget(window);
    const QString key = it->area;
    m_tracked.erase(it);
    if (!key.isEmpty()) {
        Area &a = area(key);
        const int index = a.order.indexOf(window);
        if (index >= 0) {
            a.order.removeAt(index);
            a.columns.removeAt(index);
            a.columns = Arrange::compactColumns(a.columns);
            a.strip = Arrange::stripRemove(a.strip, index);
        }
    }
}

// Joins a layout: normal, resizable windows that belong to one desktop.
// Left out: dialogs and anything with a parent, pop-ups, fixed-size
// windows, windows kept on top or below, ones on every desktop or left off
// the taskbar, the desktop's own surfaces and the apps chosen to float in
// Settings. Windows mode's apps join too: wildos-rdp hands the size KWin
// gives them on to Windows, as it does for a snap, and one whose size
// Windows keeps fixed just keeps it in its place. Their loading windows
// join once the app has them (LoadingWindows).
bool Tiling::tileable(KWin::Window *window) const
{
    if (!window || window->isDeleted() || window->isInternal() || window->isUnmanaged() || !window->isClient()) {
        return false;
    }
    if (m_loading->holds(window)) {
        return false;
    }
    if (!window->isNormalWindow() || window->isTransient() || window->isModal() || window->isSpecialWindow() || window->isPopupWindow()) {
        return false;
    }
    if (window->skipTaskbar() || window->isOnAllDesktops() || window->desktops().size() != 1 || window->keepAbove() || window->keepBelow()) {
        return false;
    }
    if (!window->isResizable() || !window->output()) {
        return false;
    }
    const QSizeF min = window->minSize();
    const QSizeF max = window->maxSize();
    if (max.width() > 0 && max.height() > 0 && max.width() < 32767 && min == max) {
        return false;
    }
    const QString id = appIdOf(window);
    if (shellApp(id) || shellApp(window->resourceName())) {
        return false;
    }
    return !m_floatApps.contains(id, Qt::CaseInsensitive) && !m_floatApps.contains(window->resourceClass(), Qt::CaseInsensitive);
}

// A window in a layout keeps its place but takes no room while it is
// minimised, maximised or full screen.
bool Tiling::takesPart(KWin::Window *window) const
{
    const auto it = m_tracked.constFind(window);
    if (it == m_tracked.constEnd() || it->area.isEmpty()) {
        return false;
    }
    return !window->isMinimized() && !window->isFullScreen() && window->maximizeMode() != KWin::MaximizeFull && !window->isHiddenByShowDesktop();
}

QString Tiling::areaKey(const KWin::VirtualDesktop *desktop, const KWin::Output *output) const
{
    if (!desktop || !output) {
        return {};
    }
    return desktop->id() + QLatin1Char('|') + output->name();
}

QString Tiling::areaKeyOf(KWin::Window *window) const
{
    if (window->desktops().size() != 1) {
        return {};
    }
    return areaKey(window->desktops().first(), window->output());
}

QString Tiling::activeAreaKey() const
{
    return areaKey(KWin::VirtualDesktopManager::self()->currentDesktop(), KWin::workspace()->activeOutput());
}

Tiling::Area &Tiling::area(const QString &key)
{
    auto it = m_areas.find(key);
    if (it == m_areas.end()) {
        Area a;
        a.key = key;
        a.params.outerGap = m_gaps ? gapOn : gapOff;
        a.params.innerGap = a.params.outerGap;
        it = m_areas.emplace(key, a).first;
    }
    return it->second;
}

KWin::Output *Tiling::outputOf(const QString &key) const
{
    const QString name = key.section(QLatin1Char('|'), 1);
    for (KWin::Output *output : KWin::workspace()->outputs()) {
        if (output->name() == name) {
            return output;
        }
    }
    return nullptr;
}

KWin::VirtualDesktop *Tiling::desktopOf(const QString &key) const
{
    return KWin::VirtualDesktopManager::self()->desktopForId(key.section(QLatin1Char('|'), 0, 0));
}

QRectF Tiling::roomOf(const QString &key) const
{
    KWin::Output *output = outputOf(key);
    KWin::VirtualDesktop *desktop = desktopOf(key);
    if (!output || !desktop) {
        return {};
    }
    return KWin::workspace()->clientArea(KWin::MaximizeArea, output, desktop);
}

bool Tiling::dockedOn() const
{
    return KWin::effects && KWin::effects->isEffectLoaded(QStringLiteral("wildos_docked"));
}

void Tiling::scheduleSync()
{
    m_syncTimer.start();
}

// Brings every window's membership up to date (which layout it is in, if
// any) and places the windows of every layout.
void Tiling::sync()
{
    if (dockedOn()) {
        if (!m_wasDocked) {
            m_wasDocked = true;
            const auto windows = m_tracked.keys();
            for (KWin::Window *window : windows) {
                if (!m_tracked[window].area.isEmpty()) {
                    leave(window, false);
                }
            }
            publishStrips();
        }
        return;
    }
    m_wasDocked = false;

    for (KWin::Window *window : KWin::workspace()->windows()) {
        const auto it = m_tracked.find(window);
        if (it == m_tracked.end()) {
            continue;
        }
        QString want;
        if (!it->floated && tileable(window)) {
            want = areaKeyOf(window);
            if (!want.isEmpty() && area(want).kind == Kind::Off) {
                want.clear();
            }
        }
        // A window parked below the screens can report another screen as
        // its own; it still belongs to its strip.
        if (it->parked && !it->area.isEmpty() && area(it->area).kind == Kind::Emerge && window->desktops().size() == 1
            && window->desktops().first() == desktopOf(it->area)) {
            continue;
        }
        if (it->area == want) {
            continue;
        }
        if (!it->area.isEmpty()) {
            leave(window, false);
        }
        if (!want.isEmpty()) {
            join(window, want);
        }
    }
    // A strip keeps the window in use in view (a window that just opened).
    if (KWin::Window *active = KWin::workspace()->activeWindow(); active && takesPart(active)) {
        Area &a = area(m_tracked[active].area);
        if (a.kind == Kind::Emerge) {
            showInStrip(a, active);
        }
    }
    relayoutAll();
}

void Tiling::join(KWin::Window *window, const QString &key, int index)
{
    Tracked &t = m_tracked[window];
    Area &a = area(key);
    if (index < 0 || index > a.order.size()) {
        index = a.order.size();
    }
    int focus = -1;
    if (KWin::Window *active = KWin::workspace()->activeWindow(); active && active != window) {
        focus = a.order.indexOf(active);
    }
    a.columns.insert(index, Arrange::columnForNew(a.columns, focus));
    a.columns = Arrange::compactColumns(a.columns);
    // On the strip a new window opens as a column beside the one in use, as
    // in niri, or at the end.
    const int besideColumn = focus >= 0 ? a.strip.columns.value(focus, -1) + 1 : a.strip.widths.size();
    a.strip = Arrange::stripAddColumn(a.strip, index, besideColumn, Arrange::stripDefaultWidth);
    a.order.insert(index, window);
    t.area = key;
    t.requested = QRectF();
    if (!window->isFullScreen() && window->maximizeMode() == KWin::MaximizeRestore) {
        t.floating = window->moveResizeGeometry();
    }
    if (window->quickTileMode() != KWin::QuickTileMode(KWin::QuickTileFlag::None)) {
        m_applying = true;
        window->requestTile(nullptr);
        m_applying = false;
    }
}

void Tiling::leave(KWin::Window *window, bool restore)
{
    Tracked &t = m_tracked[window];
    if (!t.area.isEmpty()) {
        Area &a = area(t.area);
        const int index = a.order.indexOf(window);
        if (index >= 0) {
            a.order.removeAt(index);
            a.columns.removeAt(index);
            a.columns = Arrange::compactColumns(a.columns);
            a.strip = Arrange::stripRemove(a.strip, index);
        }
    }
    t.parked = false;
    t.area.clear();
    t.requested = QRectF();
    t.slot = QRectF();
    if (restore && t.floating.isValid() && !window->isFullScreen() && window->maximizeMode() == KWin::MaximizeRestore && !window->isDeleted()) {
        // Back to its old size, kept on the screen it is on now.
        const QRectF room = KWin::workspace()->clientArea(KWin::MaximizeArea, window);
        QRectF r = t.floating;
        r.setSize(r.size().boundedTo(room.size()));
        if (!room.contains(r)) {
            r.moveCenter(room.center());
        }
        m_applying = true;
        window->moveResize(r);
        m_applying = false;
    }
}

QList<KWin::Window *> Tiling::partakers(const Area &a) const
{
    QList<KWin::Window *> out;
    for (const auto &window : a.order) {
        if (window && takesPart(window)) {
            out.append(window);
        }
    }
    return out;
}

void Tiling::relayout(const QString &key)
{
    const auto it = m_areas.find(key);
    if (it == m_areas.end() || it->second.kind == Kind::Off) {
        return;
    }
    Area &a = it->second;
    const QRectF room = roomOf(key);
    if (room.isEmpty()) {
        return;
    }
    if (a.kind == Kind::Emerge) {
        a.strip.vertical = stripVertical(room);
        placeStrip(a, room);
        return;
    }
    QList<KWin::Window *> windows;
    Arrange::Params params = a.params;
    params.columns.clear();
    for (int i = 0; i < a.order.size(); ++i) {
        KWin::Window *window = a.order[i];
        if (window && takesPart(window)) {
            windows.append(window);
            params.columns.append(a.columns.value(i));
        }
    }
    const QList<QRectF> rects = Arrange::arrange(a.kind, room, windows.size(), params);
    m_applying = true;
    for (int i = 0; i < windows.size() && i < rects.size(); ++i) {
        KWin::Window *window = windows[i];
        Tracked &t = m_tracked[window];
        if ((window->isInteractiveMove() || window->isInteractiveResize())) {
            continue;
        }
        if (window->quickTileMode() != KWin::QuickTileMode(KWin::QuickTileFlag::None)) {
            window->requestTile(nullptr);
            t.requested = QRectF();
        }
        t.slot = rects[i];
        t.parked = false;
        if (rects[i] == t.requested) {
            continue;
        }
        t.requested = rects[i];
        window->moveResize(rects[i]);
    }
    m_applying = false;
}

// The strip of the windows that take part (not minimised, maximised or full
// screen), in their order: a column whose windows all sit out drops out.
Arrange::Strip Tiling::shownStrip(const Area &a, QList<KWin::Window *> *windows) const
{
    Arrange::Strip shown;
    shown.offset = a.strip.offset;
    shown.vertical = a.strip.vertical;
    QList<int> map(a.strip.widths.size(), -1);
    QList<int> used;
    for (int i = 0; i < a.order.size(); ++i) {
        KWin::Window *window = a.order[i];
        const int c = a.strip.columns.value(i, -1);
        if (window && takesPart(window) && c >= 0 && c < map.size() && !used.contains(c)) {
            used.append(c);
        }
    }
    std::sort(used.begin(), used.end());
    for (int c : used) {
        map[c] = shown.widths.size();
        shown.widths.append(a.strip.widths[c]);
    }
    for (int i = 0; i < a.order.size(); ++i) {
        KWin::Window *window = a.order[i];
        const int c = a.strip.columns.value(i, -1);
        if (window && takesPart(window) && c >= 0 && c < map.size() && map[c] >= 0) {
            shown.columns.append(map[c]);
            if (windows) {
                windows->append(window);
            }
        }
    }
    return shown;
}

// Slides the view the least that shows the window's column, or puts it in
// the middle.
void Tiling::showInStrip(Area &a, KWin::Window *window, bool centre)
{
    QList<KWin::Window *> windows;
    const Arrange::Strip shown = shownStrip(a, &windows);
    const int i = windows.indexOf(window);
    if (i < 0) {
        return;
    }
    a.strip.offset = centre ? Arrange::stripCentre(shown, shown.columns[i]) : Arrange::stripShow(shown, shown.columns[i]);
}

// Places a strip's windows. A column wholly off the view parks below every
// screen, where no screen can show it (a window just past the edge would be
// on the neighbouring screen). A column part in view runs off the edge at
// its full width, unless there is a screen on that side, where it stops at
// the edge instead.
void Tiling::placeStrip(Area &a, const QRectF &room)
{
    QList<KWin::Window *> windows;
    const Arrange::Strip shown = shownStrip(a, &windows);
    const QList<QRectF> rects = Arrange::arrangeStrip(room, shown, a.params.outerGap, a.params.innerGap);

    double bottom = room.bottom();
    // Screens touching the strip's ends: left and right, or above and below
    // on a vertical strip.
    bool screenBefore = false;
    bool screenAfter = false;
    for (KWin::Output *output : KWin::workspace()->outputs()) {
        const QRectF g = output->geometryF();
        bottom = std::max(bottom, g.bottom());
        if (shown.vertical) {
            const bool over = g.left() < room.right() && g.right() > room.left();
            screenBefore = screenBefore || (over && std::abs(g.bottom() - room.top()) <= 1);
            screenAfter = screenAfter || (over && std::abs(g.top() - room.bottom()) <= 1);
        } else {
            const bool beside = g.top() < room.bottom() && g.bottom() > room.top();
            screenBefore = screenBefore || (beside && std::abs(g.right() - room.left()) <= 1);
            screenAfter = screenAfter || (beside && std::abs(g.left() - room.right()) <= 1);
        }
    }

    m_applying = true;
    for (int i = 0; i < windows.size() && i < rects.size(); ++i) {
        KWin::Window *window = windows[i];
        Tracked &t = m_tracked[window];
        if (window->isInteractiveMove() || window->isInteractiveResize()) {
            continue;
        }
        if (window->quickTileMode() != KWin::QuickTileMode(KWin::QuickTileFlag::None)) {
            window->requestTile(nullptr);
            t.requested = QRectF();
        }
        QRectF r = rects[i];
        t.slot = r;
        // Within the outer gap of the edge counts as out of view.
        const double gap = a.params.outerGap;
        const bool off = shown.vertical ? (r.bottom() <= room.top() + gap || r.top() >= room.bottom() - gap)
                                        : (r.right() <= room.left() + gap || r.left() >= room.right() - gap);
        if (off) {
            r.moveTopLeft(QPointF(room.left(), std::round(bottom) + 16));
        } else if (shown.vertical) {
            if (screenBefore && r.top() < room.top()) {
                r.setTop(room.top());
            }
            if (screenAfter && r.bottom() > room.bottom()) {
                r.setBottom(room.bottom());
            }
        } else {
            if (screenBefore && r.left() < room.left()) {
                r.setLeft(room.left());
            }
            if (screenAfter && r.right() > room.right()) {
                r.setRight(room.right());
            }
        }
        t.parked = off;
        if (r == t.requested) {
            continue;
        }
        t.requested = r;
        window->moveResize(r);
    }
    m_applying = false;
}

// A window dropped on another on the strip: on its top or bottom quarter it
// stacks into that column above or below it, on its left or right quarter
// it becomes a column of its own on that side, and in the middle the two
// change places.
void Tiling::dropInStrip(Area &a, KWin::Window *window, KWin::Window *target, const QPointF &pos)
{
    const QRectF slot = slotOf(target);
    const int i = a.order.indexOf(window);
    if (i < 0 || slot.isEmpty()) {
        return;
    }
    // Along the strip and across it: across stacks into the column, along
    // makes a column of its own.
    double fx = (pos.x() - slot.left()) / slot.width();
    double fy = (pos.y() - slot.top()) / slot.height();
    if (a.strip.vertical) {
        std::swap(fx, fy);
    }
    const bool stack = fy < 0.25 || fy > 0.75;
    const bool beside = !stack && (fx < 0.25 || fx > 0.75);
    if (!stack && !beside) {
        a.order.swapItemsAt(i, a.order.indexOf(target));
        return;
    }
    const double width = a.strip.widths.value(a.strip.columns.value(i), Arrange::stripDefaultWidth);
    a.order.removeAt(i);
    a.columns.removeAt(i);
    a.strip = Arrange::stripRemove(a.strip, i);
    const int j = a.order.indexOf(target);
    const int column = a.strip.columns.value(j);
    if (stack) {
        const int at = fy < 0.25 ? j : j + 1;
        a.strip = Arrange::stripAddToColumn(a.strip, at, column);
        a.order.insert(at, window);
        a.columns.insert(at, a.columns.value(j));
    } else {
        const int at = fx < 0.25 ? j : j + 1;
        a.strip = Arrange::stripAddColumn(a.strip, at, fx < 0.25 ? column : column + 1, width);
        a.order.insert(at, window);
        a.columns.insert(at, a.columns.value(j));
    }
}

// Desktops in more than one row (Settings > Multitasking > Desktops): the
// window goes to the desktop above (-1) or below (1), and the screen goes
// with it, as Windows key + Alt + Up or Down on an arranged desktop. False
// when there is no desktop that way.
bool Tiling::toRow(KWin::Window *window, int direction)
{
    KWin::VirtualDesktopManager *desktops = KWin::VirtualDesktopManager::self();
    if (desktops->rows() < 2 || window->desktops().size() != 1) {
        return false;
    }
    KWin::VirtualDesktop *next = desktops->inDirection(window->desktops().first(), direction < 0 ? KWin::VirtualDesktopManager::Direction::Up
                                                                                                   : KWin::VirtualDesktopManager::Direction::Down, false);
    if (!next || next == window->desktops().first()) {
        return false;
    }
    window->setDesktops({next});
    desktops->setCurrent(next);
    KWin::workspace()->activateWindow(window);
    scheduleSync();
    return true;
}

// Windows key with the mouse wheel: over a scrolling strip it goes to the
// next column along, which slides the view to it; elsewhere, with desktops
// in more than one row, to the desktop below or above.
bool Tiling::pointerAxis(KWin::PointerAxisEvent *event)
{
    if (event->modifiersRelevantForGlobalShortcuts != Qt::MetaModifier) {
        return false;
    }
    const QString key = areaKey(KWin::VirtualDesktopManager::self()->currentDesktop(), KWin::workspace()->outputAt(event->position));
    const auto it = m_areas.find(key);
    if (it == m_areas.end() || it->second.kind != Kind::Emerge) {
        KWin::VirtualDesktopManager *desktops = KWin::VirtualDesktopManager::self();
        if (desktops->rows() < 2 || event->orientation != Qt::Vertical) {
            return false;
        }
        m_wheel += event->deltaV120 != 0 ? event->deltaV120 : (event->delta > 0 ? 120 : -120);
        if (std::abs(m_wheel) >= 120) {
            const bool down = (m_wheel > 0) != event->inverted;
            m_wheel = 0;
            if (KWin::VirtualDesktop *next = desktops->inDirection(desktops->currentDesktop(),
                                                                   down ? KWin::VirtualDesktopManager::Direction::Down
                                                                        : KWin::VirtualDesktopManager::Direction::Up,
                                                                   false)) {
                desktops->setCurrent(next);
            }
        }
        return true;
    }
    m_wheel += event->deltaV120 != 0 ? event->deltaV120 : (event->delta > 0 ? 120 : -120);
    if (std::abs(m_wheel) >= 120) {
        const int direction = (m_wheel > 0) != event->inverted ? 1 : -1;
        m_wheel = 0;
        KWin::Window *active = KWin::workspace()->activeWindow();
        if (!active || !takesPart(active) || m_tracked[active].area != key) {
            // Starts from the column in view on the left.
            QList<KWin::Window *> windows;
            shownStrip(it->second, &windows);
            if (!windows.isEmpty()) {
                KWin::workspace()->activateWindow(windows.first());
            }
            return true;
        }
        focusNeighbour(direction);
    }
    return true;
}

// The strip runs up and down on a screen turned upright.
bool Tiling::stripVertical(const QRectF &room) const
{
    return room.height() > room.width();
}

void Tiling::publishStrips()
{
    QStringList strips;
    QStringList vertical;
    if (!dockedOn()) {
        for (const auto &[key, a] : m_areas) {
            if (a.kind == Kind::Emerge) {
                strips.append(key);
                if (stripVertical(roomOf(key))) {
                    vertical.append(key);
                }
            }
        }
    }
    KWin::workspace()->setProperty(stripsProperty, strips);
    KWin::workspace()->setProperty(verticalStripsProperty, vertical);
}

// Three fingers sideways on a strip: one column along (1) or back (-1).
void Tiling::stepStrip(int direction)
{
    focusNeighbour(direction);
}

void Tiling::relayoutAll()
{
    publishStrips();
    for (const auto &[key, a] : m_areas) {
        if (a.kind != Kind::Off) {
            relayout(key);
        }
    }
}

QRectF Tiling::slotOf(KWin::Window *window) const
{
    const auto it = m_tracked.constFind(window);
    return it == m_tracked.constEnd() ? QRectF() : it->slot;
}

// The window in a layout under pos, the one on top where they overlap.
KWin::Window *Tiling::partakerAt(const QPointF &pos, KWin::Window *except) const
{
    const QList<KWin::Window *> stack = KWin::workspace()->stackingOrder();
    for (auto it = stack.crbegin(); it != stack.crend(); ++it) {
        KWin::Window *window = *it;
        if (window == except || !takesPart(window) || !window->isOnCurrentDesktop()) {
            continue;
        }
        const QRectF slot = slotOf(window);
        if ((slot.isValid() ? slot : window->frameGeometry()).contains(pos)) {
            return window;
        }
    }
    return nullptr;
}

// A window in a layout let go after a drag: dropped on another window in a
// layout, the two change places (or it moves into that layout, at that
// place); dropped on the empty part of a desktop with a layout, it joins it
// at the end; dropped on one without, it stays there, floating. Anywhere
// else it goes back to its place.
void Tiling::moveFinished(KWin::Window *window)
{
    Tracked &t = m_tracked[window];
    if (t.area.isEmpty()) {
        return;
    }
    const QPointF pos = KWin::input()->pointer()->pos();
    // KWin may snap a window dropped on a screen edge after this; that snap
    // is undone, not taken as a move one place along.
    m_dropped = window;
    QTimer::singleShot(0, this, [this] {
        m_dropped = nullptr;
    });
    if (window->quickTileMode() != KWin::QuickTileMode(KWin::QuickTileFlag::None)) {
        m_applying = true;
        window->requestTile(nullptr);
        m_applying = false;
    }
    if (window->maximizeMode() != KWin::MaximizeRestore) {
        window->setMaximize(false, false);
    }
    const QString from = t.area;
    // Dropped on one of the desktop's own pop-ups: the snap layouts picker
    // at the top of the screen takes the window from here (it takes it out
    // of the layout to snap it, or arranges the desktop with it). Anything
    // it leaves in the layout goes back to its place once it has finished.
    for (KWin::Window *w : KWin::workspace()->windows()) {
        if (w->isInternal() && w->isShown() && w->frameGeometry().contains(pos)) {
            t.requested = QRectF();
            QTimer::singleShot(400, this, [this, from] {
                relayout(from);
            });
            return;
        }
    }
    // Let go at the left or right edge of the screen (KWin's edge snap
    // waits during the drag): to that end of the layout.
    if (KWin::Output *output = KWin::workspace()->outputAt(pos)) {
        const QRectF g = output->geometryF();
        const bool atLeft = pos.x() <= g.left() + 2;
        const bool atRight = pos.x() >= g.right() - 2;
        if ((atLeft || atRight) && areaKey(KWin::VirtualDesktopManager::self()->currentDesktop(), output) == from) {
            Area &a = area(from);
            const int i = a.order.indexOf(window);
            if (a.kind == Kind::Emerge) {
                const double width = a.strip.widths.value(a.strip.columns.value(i), Arrange::stripDefaultWidth);
                const int column = a.strip.columns.value(i);
                const bool alone = a.strip.columns.count(column) == 1;
                if (!(alone && column == (atLeft ? 0 : a.strip.widths.size() - 1))) {
                    a.strip = Arrange::stripRemove(a.strip, i);
                    a.order.removeAt(i);
                    a.columns.removeAt(i);
                    const int at = atLeft ? 0 : a.order.size();
                    a.strip = Arrange::stripAddColumn(a.strip, at, atLeft ? 0 : a.strip.widths.size(), width);
                    a.order.insert(at, window);
                    a.columns.insert(at, a.columns.value(atLeft ? 0 : a.columns.size() - 1));
                }
                showInStrip(a, window);
            } else {
                const QList<KWin::Window *> windows = partakers(a);
                KWin::Window *end = atLeft ? windows.value(0) : windows.value(windows.size() - 1);
                if (end && end != window) {
                    a.order.swapItemsAt(i, a.order.indexOf(end));
                }
            }
            for (const auto &w : std::as_const(a.order)) {
                if (w) {
                    m_tracked[w].requested = QRectF();
                }
            }
            relayout(from);
            return;
        }
    }
    if (KWin::Window *target = partakerAt(pos, window)) {
        const QString to = m_tracked[target].area;
        Area &src = area(from);
        Area &dst = area(to);
        const int i = src.order.indexOf(window);
        const int j = dst.order.indexOf(target);
        if (from == to && src.kind == Kind::Emerge) {
            dropInStrip(src, window, target, pos);
            showInStrip(src, window);
        } else if (from == to) {
            src.order.swapItemsAt(i, j);
        } else {
            leave(window, false);
            if (window->output() != outputOf(to)) {
                window->sendToOutput(outputOf(to));
            }
            join(window, to, dst.order.indexOf(target));
        }
        t.requested = QRectF();
        m_tracked[target].requested = QRectF();
        relayout(from);
        relayout(to);
        return;
    }
    const QString here = areaKey(KWin::VirtualDesktopManager::self()->currentDesktop(), KWin::workspace()->outputAt(pos));
    if (here != from) {
        leave(window, false);
        if (!here.isEmpty() && area(here).kind != Kind::Off) {
            join(window, here);
        }
        relayout(from);
        relayout(here);
        return;
    }
    t.requested = QRectF();
    relayout(from);
}

// Dragging an edge between the main column and the rest moves that edge;
// any other resize goes back to the layout's size.
void Tiling::resizeFinished(KWin::Window *window)
{
    Tracked &t = m_tracked[window];
    if (t.area.isEmpty()) {
        return;
    }
    Area &a = area(t.area);
    const QRectF room = roomOf(t.area);
    const QRectF frame = window->frameGeometry();
    const QList<KWin::Window *> windows = partakers(a);
    const int index = windows.indexOf(window);
    if (room.width() > 0 && index >= 0 && windows.size() > 1) {
        const bool main = index < a.params.mainCount;
        if (a.kind == Kind::MasterStack) {
            const double edge = main ? frame.right() : frame.left();
            a.params.mainRatio = std::clamp((edge - room.left()) / room.width(), Arrange::minRatio, Arrange::maxRatio);
            saveLayouts();
        } else if (a.kind == Kind::CenterTile && main) {
            a.params.centreRatio = std::clamp(frame.width() / room.width(), Arrange::minRatio, Arrange::maxRatio);
            saveLayouts();
        }
    }
    // On the strip any edge changes the column's width; nothing else moves
    // but the view.
    if (a.kind == Kind::Emerge && room.width() > 0) {
        const int i = a.order.indexOf(window);
        const int c = a.strip.columns.value(i, -1);
        if (c >= 0 && c < a.strip.widths.size()) {
            a.strip.widths[c] = a.strip.vertical ? std::clamp(frame.height() / (room.height() - 2 * a.params.outerGap), 0.1, 1.0)
                                                 : std::clamp(frame.width() / (room.width() - 2 * a.params.outerGap), 0.1, 1.0);
            showInStrip(a, window);
        }
    }
    for (KWin::Window *w : windows) {
        m_tracked[w].requested = QRectF();
    }
    relayout(t.area);
}

// Windows key with Left or Right, or a drag to a screen edge, asks KWin to
// snap the window. In a layout that moves it one place that way instead.
void Tiling::quickTiled(KWin::Window *window)
{
    if (m_applying || window->isInteractiveMove() || !takesPart(window)) {
        return;
    }
    const KWin::QuickTileMode mode = window->quickTileMode();
    if (mode == KWin::QuickTileMode(KWin::QuickTileFlag::None)) {
        return;
    }
    m_applying = true;
    window->requestTile(nullptr);
    m_applying = false;
    // swapWith measures from the window's place in the layout, which it
    // still has: the snap has only moved it on screen.
    const bool vertical = area(m_tracked[window].area).kind == Kind::Emerge && area(m_tracked[window].area).strip.vertical;
    // Windows key + Alt + Up or Down with desktops in more than one row:
    // the window goes to the desktop above or below.
    const bool upOrDown = (mode & KWin::QuickTileFlag::Top) || (mode & KWin::QuickTileFlag::Bottom);
    if (window != m_dropped && !vertical && upOrDown && toRow(window, (mode & KWin::QuickTileFlag::Top) ? -1 : 1)) {
        return;
    }
    if (window != m_dropped && vertical && (mode & KWin::QuickTileFlag::Top)) {
        swapWith(window, -1);
    } else if (window != m_dropped && vertical && (mode & KWin::QuickTileFlag::Bottom)) {
        swapWith(window, 1);
    } else if (window != m_dropped && (mode & KWin::QuickTileFlag::Left)) {
        swapWith(window, -1);
    } else if (window != m_dropped && (mode & KWin::QuickTileFlag::Right)) {
        swapWith(window, 1);
    } else {
        m_tracked[window].requested = QRectF();
        relayout(m_tracked[window].area);
    }
}

// Swaps a window with its nearest neighbour to the left (-1) or right (1)
// by where they are on the screen, which works the same in every layout.
void Tiling::swapWith(KWin::Window *window, int direction)
{
    const QString key = m_tracked[window].area;
    Area &a = area(key);
    // On the strip the whole column moves, with its width and any windows
    // stacked in it, as in niri.
    if (a.kind == Kind::Emerge) {
        const int c = a.strip.columns.value(a.order.indexOf(window), -1);
        if (c >= 0) {
            a.strip = Arrange::stripSwapColumns(a.strip, c, c + direction);
        }
        for (const auto &w : std::as_const(a.order)) {
            if (w) {
                m_tracked[w].requested = QRectF();
            }
        }
        showInStrip(a, window);
        relayout(key);
        return;
    }
    const QPointF here = slotOf(window).isValid() ? slotOf(window).center() : window->frameGeometry().center();
    KWin::Window *best = nullptr;
    double bestScore = 0;
    for (KWin::Window *other : partakers(a)) {
        if (other == window) {
            continue;
        }
        const QPointF there = slotOf(other).isValid() ? slotOf(other).center() : other->frameGeometry().center();
        const double dx = (there.x() - here.x()) * direction;
        if (dx <= 1) {
            continue;
        }
        const double score = dx + 2 * std::abs(there.y() - here.y());
        if (!best || score < bestScore) {
            best = other;
            bestScore = score;
        }
    }
    if (best) {
        const int i = a.order.indexOf(window);
        const int j = a.order.indexOf(best);
        a.order.swapItemsAt(i, j);
        m_tracked[best].requested = QRectF();
    }
    m_tracked[window].requested = QRectF();
    if (a.kind == Kind::Emerge) {
        showInStrip(a, window);
    }
    relayout(key);
}

void Tiling::focusNeighbour(int direction)
{
    KWin::Window *active = KWin::workspace()->activeWindow();
    if (!active || !takesPart(active)) {
        return;
    }
    Area &a = area(m_tracked[active].area);
    const QList<KWin::Window *> windows = partakers(a);
    if (windows.size() < 2) {
        return;
    }
    KWin::Window *next = nullptr;
    if (a.kind == Kind::Emerge) {
        // The next column along the strip, either direction it runs: its
        // window nearest the top of the stack.
        QList<KWin::Window *> shownWindows;
        const Arrange::Strip shown = shownStrip(a, &shownWindows);
        const int c = shown.columns.value(shownWindows.indexOf(active), -1) + direction;
        const QList<KWin::Window *> stack = KWin::workspace()->stackingOrder();
        for (auto it = stack.crbegin(); it != stack.crend() && !next; ++it) {
            const int j = shownWindows.indexOf(*it);
            if (j >= 0 && shown.columns[j] == c) {
                next = *it;
            }
        }
    } else if (a.kind == Kind::Monocle) {
        // One at a time: the keys step through the windows in order.
        next = windows[(windows.indexOf(active) + direction + windows.size()) % windows.size()];
    } else {
        const QPointF here = slotOf(active).center();
        double bestScore = 0;
        for (KWin::Window *other : windows) {
            const QPointF there = slotOf(other).center();
            const double dx = (there.x() - here.x()) * direction;
            if (other == active || dx <= 1) {
                continue;
            }
            const double score = dx + 2 * std::abs(there.y() - here.y());
            if (!next || score < bestScore) {
                next = other;
                bestScore = score;
            }
        }
    }
    if (next) {
        KWin::workspace()->activateWindow(next);
        KWin::workspace()->raiseWindow(next);
    }
}

void Tiling::makeMain()
{
    KWin::Window *active = KWin::workspace()->activeWindow();
    if (!active || !takesPart(active)) {
        return;
    }
    Area &a = area(m_tracked[active].area);
    // On the strip there is no main window: the key puts the window's column
    // in the middle of the view instead.
    if (a.kind == Kind::Emerge) {
        showInStrip(a, active, true);
        relayout(a.key);
        return;
    }
    const int i = a.order.indexOf(active);
    const int first = a.order.indexOf(partakers(a).value(0));
    if (i < 0 || first < 0 || i == first) {
        return;
    }
    a.order.swapItemsAt(i, first);
    for (const auto &w : a.order) {
        if (w) {
            m_tracked[w].requested = QRectF();
        }
    }
    relayout(a.key);
}

void Tiling::growMain(double step)
{
    Area &a = area(activeAreaKey());
    if (a.kind == Kind::MasterStack) {
        a.params.mainRatio = std::clamp(a.params.mainRatio + step, Arrange::minRatio, Arrange::maxRatio);
    } else if (a.kind == Kind::CenterTile) {
        a.params.centreRatio = std::clamp(a.params.centreRatio + step, Arrange::minRatio, Arrange::maxRatio);
    } else if (a.kind == Kind::Emerge) {
        // The window's column steps through a third, half, two thirds and
        // the whole view.
        KWin::Window *active = KWin::workspace()->activeWindow();
        const int i = active ? a.order.indexOf(active) : -1;
        const int c = a.strip.columns.value(i, -1);
        if (c < 0 || c >= a.strip.widths.size()) {
            return;
        }
        a.strip.widths[c] = Arrange::stripNextWidth(a.strip.widths[c], step > 0 ? 1 : -1);
        showInStrip(a, active);
        relayout(a.key);
        return;
    } else {
        return;
    }
    saveLayouts();
    relayout(a.key);
}

void Tiling::toggleFloat()
{
    KWin::Window *window = KWin::workspace()->activeWindow();
    if (!window || !m_tracked.contains(window)) {
        return;
    }
    Tracked &t = m_tracked[window];
    if (!t.area.isEmpty()) {
        const QString key = t.area;
        t.floated = true;
        leave(window, true);
        relayout(key);
    } else if (t.floated) {
        t.floated = false;
        sync();
    }
}

// The on-screen message the volume and keyboard keys show. Loomra OS's
// Osd.qml draws an icon named wildos-arrange-<layout> as that layout's
// picture, with the text's two parts, the layout and the desktop, split by a
// tab. A Plasma without it shows the words.
void Tiling::announce(Kind kind)
{
    KWin::VirtualDesktop *desktop = KWin::VirtualDesktopManager::self()->currentDesktop();
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/org/kde/osdService"),
                                                  QStringLiteral("org.kde.osdService"), QStringLiteral("showText"));
    message << QStringLiteral("wildos-arrange-") + Arrange::kindName(kind)
            << Arrange::kindTitle(kind) + QLatin1Char('\t') + (desktop ? desktop->name() : QString());
    QDBusConnection::sessionBus().asyncCall(message);
}

// From the snap layouts flyout: a snap zone chosen for a window on an
// arranged desktop takes it out of the layout first, so the snap holds.
void Tiling::floatWindow(const QString &windowId)
{
    KWin::Window *window = KWin::workspace()->findWindow(QUuid(windowId));
    if (!window || !m_tracked.contains(window)) {
        return;
    }
    Tracked &t = m_tracked[window];
    if (t.area.isEmpty()) {
        return;
    }
    const QString key = t.area;
    t.floated = true;
    leave(window, false);
    relayout(key);
}

// From the snap layouts flyout: arranges the window's desktop in a layout,
// with that window as the main one.
void Tiling::arrangeWith(const QString &windowId, const QString &kind)
{
    KWin::Window *window = KWin::workspace()->findWindow(QUuid(windowId));
    if (!window || !m_tracked.contains(window) || window->desktops().size() != 1 || !window->output()) {
        return;
    }
    if (window->maximizeMode() != KWin::MaximizeRestore) {
        window->setMaximize(false, false);
    }
    m_tracked[window].floated = false;
    setLayoutFor(window->desktops().first()->id(), window->output()->name(), kind);
    sync();
    const QString key = m_tracked[window].area;
    if (key.isEmpty()) {
        return;
    }
    Area &a = area(key);
    // Changes places with the first window, as making it the main one does.
    const int i = a.order.indexOf(window);
    if (i > 0) {
        a.order.swapItemsAt(i, 0);
        for (const auto &w : std::as_const(a.order)) {
            if (w) {
                m_tracked[w].requested = QRectF();
            }
        }
        relayout(key);
    }
    KWin::workspace()->activateWindow(window);
}

void Tiling::activeChanged()
{
    const QString now = activeLayout();
    if (now != m_lastActive) {
        m_lastActive = now;
        Q_EMIT layoutChanged(now);
    }
}

QString Tiling::activeLayout() const
{
    const QString key = activeAreaKey();
    const auto it = m_areas.find(key);
    return Arrange::kindName(it == m_areas.end() || dockedOn() ? Kind::Off : it->second.kind);
}

QStringList Tiling::enabledLayouts() const
{
    QStringList out;
    for (Kind kind : m_enabled) {
        out.append(Arrange::kindName(kind));
    }
    return out;
}

QString Tiling::layoutFor(const QString &desktopId, const QString &outputName) const
{
    const auto it = m_areas.find(desktopId + QLatin1Char('|') + outputName);
    return Arrange::kindName(it == m_areas.end() ? Kind::Off : it->second.kind);
}

void Tiling::setLayoutFor(const QString &desktopId, const QString &outputName, const QString &name)
{
    if (desktopId.isEmpty() || outputName.isEmpty() || dockedOn()) {
        return;
    }
    const QString key = desktopId + QLatin1Char('|') + outputName;
    Area &a = area(key);
    bool ok = false;
    Kind kind = Arrange::kindFromName(name, &ok);
    // Resume: the layout this desktop had last (Quick Settings' tile).
    if (name == QLatin1String("Resume")) {
        kind = a.last != Kind::Off ? a.last : m_enabled.value(0, Kind::MasterStack);
        ok = true;
    }
    if (!ok) {
        return;
    }
    if (a.kind == kind) {
        return;
    }
    if (kind == Kind::Off) {
        const auto order = a.order;
        for (const auto &window : order) {
            if (window) {
                leave(window, true);
            }
        }
    }
    a.kind = kind;
    if (kind != Kind::Off) {
        a.last = kind;
    }
    for (const auto &window : std::as_const(a.order)) {
        if (window) {
            m_tracked[window].requested = QRectF();
        }
    }
    saveLayouts();
    sync();
    activeChanged();
    Q_EMIT layoutsChanged();
}

void Tiling::setActiveLayout(const QString &name, bool show)
{
    KWin::VirtualDesktop *desktop = KWin::VirtualDesktopManager::self()->currentDesktop();
    KWin::Output *output = KWin::workspace()->activeOutput();
    if (!desktop || !output) {
        return;
    }
    setLayoutFor(desktop->id(), output->name(), name);
    if (show && !dockedOn()) {
        announce(Arrange::kindFromName(name));
    }
}

// Steps through the layouts chosen in Settings, then back to arranging by
// hand.
void Tiling::cycleLayout()
{
    if (dockedOn()) {
        return;
    }
    const Kind current = Arrange::kindFromName(activeLayout());
    const int index = m_enabled.indexOf(current);
    Kind next = Kind::Off;
    if (current == Kind::Off) {
        next = m_enabled.value(0, Kind::Off);
    } else if (index >= 0 && index + 1 < m_enabled.size()) {
        next = m_enabled[index + 1];
    }
    setActiveLayout(Arrange::kindName(next), true);
}

TilingBus::TilingBus(Tiling *tiling)
    : m_tiling(tiling)
{
    connect(tiling, &Tiling::layoutChanged, this, &TilingBus::layoutChanged);
    connect(tiling, &Tiling::enabledLayoutsChanged, this, &TilingBus::enabledLayoutsChanged);
    connect(tiling, &Tiling::layoutsChanged, this, &TilingBus::layoutsChanged);
}

TilingBus::~TilingBus() = default;

QString TilingBus::currentLayout() const
{
    return m_tiling->activeLayout();
}

QString TilingBus::currentLayoutDisplay() const
{
    return Arrange::kindTitle(Arrange::kindFromName(m_tiling->activeLayout()));
}

QStringList TilingBus::enabledLayouts() const
{
    return m_tiling->enabledLayouts();
}

void TilingBus::setLayout(const QString &kind)
{
    m_tiling->setActiveLayout(kind, false);
}

void TilingBus::cycleLayout()
{
    m_tiling->cycleLayout();
}

QString TilingBus::layoutFor(const QString &desktopId, const QString &outputName) const
{
    return m_tiling->layoutFor(desktopId, outputName);
}

void TilingBus::setLayoutFor(const QString &desktopId, const QString &outputName, const QString &kind)
{
    m_tiling->setLayoutFor(desktopId, outputName, kind);
}

void TilingBus::toggleFloat()
{
    m_tiling->toggleFloat();
}

void TilingBus::floatWindow(const QString &windowId)
{
    m_tiling->floatWindow(windowId);
}

void TilingBus::arrangeWith(const QString &windowId, const QString &kind)
{
    m_tiling->arrangeWith(windowId, kind);
}

}
