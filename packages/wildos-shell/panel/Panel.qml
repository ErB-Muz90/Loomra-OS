/*
    SPDX-FileCopyrightText: 2012 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Layouts 1.1
import QtQml 2.15

import org.kde.plasma.core as PlasmaCore
import org.kde.ksvg 1.0 as KSvg
import org.kde.taskmanager 0.1 as TaskManager
import org.kde.kwindowsystem 1.0
import org.kde.kirigami 2.20 as Kirigami
import org.kde.plasma.shell.panel 0.1 as Panel

import org.kde.plasma.plasmoid 2.0

import Qt5Compat.GraphicalEffects
import QtQuick.Templates as T
import Qt.labs.folderlistmodel
import org.kde.plasma.workspace.dbus as DBus
import org.kde.plasma.plasma5support as P5Support
import org.wildos.shell as WildOS
import WildOS.UI as UI

Item {
    id: root

    property Item containment

    // Wild OS draws the horizontal taskbar's glass itself, in one of the two
    // styles of the Taskbar artboard (Settings > Personalisation > Taskbar
    // style). Docked, the default: one bar 52 px tall across the bottom of
    // the screen. Floating: one pill around each run of widgets between
    // expanding spacers, so the apps in the middle and the status at the
    // right are separate panels, 62 px tall with 20 px corners and 14 px
    // above the screen edge (76 px thick in all). Both come from a single
    // panel because two Plasma panels on one edge stack on top of each other
    // on Wayland.
    // On the left or right of the screen (Settings > Personalisation >
    // Taskbar > Where it sits) the same bar stands upright as a narrow rail
    // of icons, its thickness the same three sizes.
    readonly property bool usePills: !topBar
    readonly property bool docked: !WildOS.TaskbarStyle.floating
    // The height the bar is drawn at (Settings > Personalisation > Taskbar >
    // Size: 40, 52 or 64 px docked), live while it moves to a new size or its
    // edge is dragged. Floating pills keep their 62 to 52 proportion and
    // their 14 px gap.
    readonly property real barHeight: WildOS.TaskbarStyle.height
    readonly property int pillHeight: docked ? Math.round(barHeight) : Math.round(barHeight * 62 / 52)
    readonly property int wantedThickness: docked ? pillHeight : pillHeight + 14
    readonly property int pillRadius: docked ? 0 : 20
    // The pills' band keeps to the screen edge the taskbar sits on, with
    // the floating 14 px gap between, so for the moment the panel is still
    // catching up with a new size the bar stays put on that edge.
    readonly property bool topEdge: containment?.plasmoid?.location === PlasmaCore.Types.TopEdge
    readonly property bool leftEdge: containment?.plasmoid?.location === PlasmaCore.Types.LeftEdge
    readonly property int gap: docked ? 0 : 14
    // Where the band starts across the bar: from the top or left edge of the
    // panel when the bar sits on that screen edge, otherwise measured back
    // from the far side, so it stays on the screen edge while the panel is
    // a moment behind a new size.
    readonly property int pillTop: verticalPanel ? 0 : topEdge ? gap : height - pillHeight - gap
    readonly property int pillLeft: !verticalPanel ? 0 : leftEdge ? gap : width - pillHeight - gap
    onPillTopChanged: pillTimer.restart()
    // The panel's own height (52 docked, 76 floating at Standard) is what
    // keeps maximised windows clear of the taskbar, so it follows the bar as
    // it changes size and windows take up or give back the room. Setting it
    // while the view is being built crashes plasmashell, so nothing is set
    // until the panel's widgets have settled, and then at most once a frame.
    onDockedChanged: pillTimer.restart()
    onPillHeightChanged: pillTimer.restart()
    property bool settled: false
    Timer {
        interval: 1500
        running: root.kindKnown && !root.settled
        onTriggered: {
            root.settled = true;
            root.syncThickness();
            root.syncLocation();
            root.placeLeadingSpacer();
        }
    }
    onWantedThicknessChanged: if (settled && !thicknessFrame.running) thicknessFrame.start()
    Timer {
        id: thicknessFrame
        interval: 16
        onTriggered: root.syncThickness()
    }
    // Where it sits: every taskbar follows wildosrc [Taskbar] Position, so a
    // choice in Settings or the taskbar's menu moves the bar on every
    // display. It fades out, moves and fades back in, 140 ms each way.
    readonly property int wantedLocation: {
        switch (WildOS.TaskbarStyle.edge) {
        case "top": return PlasmaCore.Types.TopEdge;
        case "left": return PlasmaCore.Types.LeftEdge;
        case "right": return PlasmaCore.Types.RightEdge;
        default: return PlasmaCore.Types.BottomEdge;
        }
    }
    onWantedLocationChanged: syncLocation()
    function syncLocation(): void {
        if (!settled || topBar || !kindKnown || !containment || moveFade.running) {
            return;
        }
        if (containment.plasmoid.location !== wantedLocation) {
            moveFade.start();
        }
    }
    SequentialAnimation {
        id: moveFade
        NumberAnimation { target: root; property: "opacity"; to: 0; duration: UI.Style.motionFast; easing.type: UI.Style.easeExit }
        ScriptAction {
            script: {
                panel.location = root.wantedLocation;
                pillTimer.restart();
            }
        }
        PauseAnimation { duration: Math.round(UI.Style.motionFast / 2) }
        NumberAnimation { target: root; property: "opacity"; to: 1; duration: UI.Style.motionFast; easing: UI.Style.easeOut }
        onFinished: root.syncLocation()
    }

    // Upright, Start sits at the top of the rail with the apps under it
    // whether the bar is centred or not, so the spacer before Start, which
    // centres them along the bottom, is set aside.
    function placeLeadingSpacer(): void {
        const layout = containment?.layoutManager?.layout;
        if (!layout || topBar) {
            return;
        }
        placeWinMode(layout);
        const children = Array.from(layout.children).filter(c => c.applet);
        for (let i = 0; i + 1 < children.length; i++) {
            if (children[i].applet.plasmoid?.pluginName === "org.kde.plasma.panelspacer"
                    && children[i + 1].applet.plasmoid?.pluginName === "org.wildos.start") {
                children[i].visible = !verticalPanel;
                return;
            }
        }
    }

    // Start leads the rail, so upright Windows mode's chip goes under Task
    // view rather than above Start. Only the items move, not the saved
    // order, so the bar along the bottom keeps the chip at its left end.
    Item { id: reorderHolder; visible: false }
    property bool reordering: false
    // Moving widgets changes the layout's children, which calls this again.
    // That settles at once when the order holds; if something keeps undoing
    // it, the chip stays where it is rather than the bar rebuilding forever.
    property int reorders: 0
    Timer { id: reorderCalm; interval: 10000; onTriggered: root.reorders = 0 }
    function placeWinMode(layout): void {
        if (reordering || reorders >= 3) {
            return;
        }
        // Plasma's Repeater in the layout never moves: a Repeater that
        // changes parent makes every widget again, in the saved order (#127).
        const all = Array.from(layout.children).filter(c => !(c instanceof Repeater));
        const name = c => c.applet?.plasmoid?.pluginName;
        const chip = all.find(c => name(c) === "org.wildos.winmode");
        const view = all.find(c => name(c) === "org.wildos.taskview") ?? all.find(c => name(c) === "org.wildos.start");
        if (!chip || !view) {
            return;
        }
        const rest = all.filter(c => c !== chip);
        const at = verticalPanel ? rest.indexOf(view) + 1 : rest.findIndex(c => c.applet);
        rest.splice(at, 0, chip);
        const first = rest.findIndex((c, i) => c !== all[i]);
        if (first < 0) {
            return;
        }
        // An item set back on its parent goes to the end, so everything
        // from the first change on is lifted off and put back in order.
        const tail = rest.slice(first);
        reorders++;
        reorderCalm.restart();
        reordering = true;
        tail.forEach(c => c.parent = reorderHolder);
        tail.forEach(c => c.parent = layout);
        reordering = false;
    }
    onVerticalPanelChanged: placeLeadingSpacer()

    function syncThickness(): void {
        if (root.settled && root.usePills && !root.topBar && panel.thickness !== root.wantedThickness) {
            panel.thickness = root.wantedThickness;
        }
    }
    property var pillRects: []
    property var watched: []
    // KWin's underglow lights the floating pills' top edges from these.
    // Only the taskbar's: the top bar's panel has the same screen name and
    // would overwrite them, so nothing is published until the panel's
    // widgets say which bar it is.
    readonly property string screenName: Screen.name
    function publishPills() {
        if (kindKnown && !topBar) {
            WildOS.PillMask.publish(screenName, pillRects, pillRadius);
        }
    }
    onPillRectsChanged: publishPills()
    onScreenNameChanged: publishPills()
    onKindKnownChanged: publishPills()

    // Wild OS has two kinds of panel: the taskbar, and the top bar
    // (Settings > Personalisation > Top bar), a panel on each screen holding
    // only org.wildos.topbar. That widget draws the whole bar, glass and
    // all, so its panel draws nothing: no pills, no background, no padding,
    // and the widget fills it. The panel still gives it the reserved space,
    // hiding at the edge and the blur behind the glass.
    property bool kindKnown: false
    property bool topBar: false
    // The widget's root item, which says how thick the bar wants to be
    // (wantedThickness: 32 Standard, 24 Compact, 42 in edit mode) and how
    // it looks (look: "glass", "clear" or "taskbar").
    property Item topBarItem: null
    readonly property int topBarThickness: topBarItem?.wantedThickness ?? 0
    readonly property bool topBarClear: topBar && (topBarItem?.look ?? "glass") === "clear"
    function updateKind() {
        const layout = containment?.layoutManager?.layout;
        let found = false;
        let item = null;
        for (const child of Array.from(layout?.children ?? [])) {
            if (!child.applet) {
                continue;
            }
            found = true;
            if (child.applet.plasmoid?.pluginName === "org.wildos.topbar") {
                item = child.applet;
                break;
            }
        }
        topBarItem = item;
        topBar = item !== null;
        kindKnown = found;
    }
    // A widget's item can be handed to its slot after the slot is made,
    // which changes no list, so keep looking until one turns up.
    Timer {
        interval: 250
        repeat: true
        running: root.containment !== null && !root.kindKnown
        onTriggered: root.updateKind()
    }

    // A display plugged in gets a taskbar of its own when "Show my taskbar
    // on all displays" is on (Settings > Personalisation > Taskbar; the
    // script is wildos-branding's taskbar-screens). The taskbar on the main
    // display asks once the screens have settled, so it is asked once.
    Connections {
        target: Qt.application
        function onScreensChanged() {
            screensTimer.restart();
        }
    }
    Timer {
        id: screensTimer
        interval: 3000
        onTriggered: {
            if (root.kindKnown && !root.topBar && root.containment?.plasmoid?.screen === 0) {
                screensRunner.connectSource("/usr/libexec/wildos/taskbar-screens");
            }
        }
    }
    P5Support.DataSource {
        id: screensRunner
        engine: "executable"
        onNewData: source => disconnectSource(source)
    }

    // Setting the thickness while the view is still being built crashes
    // plasmashell (see the taskbar's height above), so it waits until the
    // widget has settled.
    onTopBarThicknessChanged: thicknessTimer.restart()
    Timer {
        id: thicknessTimer
        interval: 200
        onTriggered: {
            if (root.topBar && root.topBarThickness > 0 && panel.thickness !== root.topBarThickness) {
                panel.thickness = root.topBarThickness;
            }
        }
    }

    function updatePills() {
        updateKind();
        const layout = containment?.layoutManager?.layout;
        if (!usePills || !layout) {
            pillRects = [];
            startCorner.start = null;
            return;
        }
        // Widgets are often still zero wide when first seen at login, so every
        // child is watched, not only the ones already laid out.
        for (const child of Array.from(layout.children)) {
            if (watched.indexOf(child) < 0) {
                watched.push(child);
                child.xChanged.connect(pillTimer.restart);
                child.widthChanged.connect(pillTimer.restart);
                child.yChanged.connect(pillTimer.restart);
                child.heightChanged.connect(pillTimer.restart);
                child.visibleChanged.connect(pillTimer.restart);
            }
        }
        updateStartCorner(layout);
        if (docked) {
            pillRects = [verticalPanel ? Qt.rect(pillLeft, 0, pillHeight, height) : Qt.rect(0, pillTop, width, pillHeight)];
            return;
        }
        const runs = [];
        let run = null;
        // Along the bar: x when it lies along the bottom or top, y upright.
        const v = verticalPanel;
        const children = Array.from(layout.children).filter(c => c.visible && (v ? c.height : c.width) > 0).sort((a, b) => v ? a.y - b.y : a.x - b.x);
        for (const child of children) {
            const plugin = child.applet?.plasmoid?.pluginName;
            if (!child.applet || plugin === "org.kde.plasma.panelspacer") {
                run = null;
                continue;
            }
            const p = child.mapToItem(root, 0, 0);
            const start = v ? p.y : p.x;
            const end = start + (v ? child.height : child.width);
            if (!run) {
                run = { left: start, right: end, first: plugin };
                runs.push(run);
            } else {
                run.right = end;
            }
        }
        // The status pill at the right end has 6 px inside its left edge and
        // 8 px inside its right; the apps pill 9 px each side. Windows mode's
        // item at the left end mirrors the status pill: it carries its own
        // 13 px and its pill starts 5 px in, 8 px before its button.
        pillRects = runs.map((r, i) => {
            const last = runs.length > 1 && i === runs.length - 1;
            const winmode = i === 0 && runs.length > 2 && r.first === "org.wildos.winmode";
            const left = Math.round(r.left - (last ? 6 : winmode ? -5 : 9));
            const right = Math.round(r.right + (last ? 8 : winmode ? 6 : 9));
            return v ? Qt.rect(pillLeft, left, pillHeight, right - left) : Qt.rect(left, pillTop, right - left, pillHeight);
        });
    }

    // Start leads the bar when nothing but spacers comes before it: aligned
    // left, or at the top of a rail. Then the strip from the screen edge to
    // the button is Start's too, as on Windows, so a flick into the corner
    // opens it.
    function updateStartCorner(layout): void {
        const v = verticalPanel;
        const children = Array.from(layout.children).filter(c => c.visible && c.applet && (v ? c.height : c.width) > 0
            && c.applet.plasmoid?.pluginName !== "org.kde.plasma.panelspacer").sort((a, b) => v ? a.y - b.y : a.x - b.x);
        const first = children.length > 0 ? children[0] : null;
        if (!first || first.applet.plasmoid?.pluginName !== "org.wildos.start") {
            startCorner.start = null;
            return;
        }
        const p = first.mapToItem(root, 0, 0);
        startCorner.reach = Math.max(0, Math.round(v ? p.y : p.x));
        startCorner.start = first.applet;
    }

    Timer {
        id: pillTimer
        interval: 0
        onTriggered: {
            root.updatePills();
            root.reportCrowding();
        }
    }

    // For "Go smaller when it fills up": how much of the bar's width its
    // widgets would want at Standard. Every widget scales with the bar, so
    // what they ask for now, divided by the scale, is what they would ask
    // for at Standard. The app buttons ask for their full width even while
    // the panel is narrowing them to fit.
    function reportCrowding(): void {
        const layout = containment?.layoutManager?.layout;
        const length = verticalPanel ? height : width;
        if (!usePills || topBar || !kindKnown || !layout || length <= 0) {
            return;
        }
        let want = docked ? 0 : 48;
        for (const child of Array.from(layout.children)) {
            if (!child.visible || !child.applet || child.applet.plasmoid?.pluginName === "org.kde.plasma.panelspacer") {
                continue;
            }
            const preferred = (verticalPanel ? child.Layout?.preferredHeight : child.Layout?.preferredWidth) ?? -1;
            want += (preferred > 0 ? preferred : verticalPanel ? child.height : child.width) + 4;
        }
        WildOS.TaskbarStyle.reportCrowding(root, want / WildOS.TaskbarStyle.scale / length);
    }
    // Apps opening and closing change the app buttons' width, which the
    // docked bar does not otherwise watch, so look again every second while
    // the setting is on.
    Timer {
        interval: 1000
        repeat: true
        running: WildOS.TaskbarStyle.shrinkWhenFull && root.usePills && !root.topBar
        onTriggered: root.reportCrowding()
    }
    onWidthChanged: pillTimer.restart()
    // The containment fills in its layout after it is handed to this view,
    // and the layout is reached through a plain script object that sends no
    // change signal, so keep looking until it has widgets to draw around.
    Timer {
        interval: 250
        repeat: true
        running: root.usePills && root.pillRects.length === 0
        onTriggered: root.updatePills()
    }
    Connections {
        target: root.containment
        function onWidthChanged() { pillTimer.restart(); }
    }
    Connections {
        target: root.containment?.layoutManager?.layout ?? null
        function onChildrenChanged() { pillTimer.restart(); root.placeLeadingSpacer(); }
        function onWidthChanged() { pillTimer.restart(); }
    }

    // KDE's network and disk activity monitors open as a line graph, which at
    // taskbar height is a faint scribble on the dark glass (#89). Dropped on
    // the taskbar they show their figures as text instead, like the clock;
    // appletCreated fires only for a widget just added, so a face someone
    // picks later in the widget's settings is kept.
    Connections {
        target: root.containment?.plasmoid ?? null
        function onAppletCreated(applet) {
            if (!applet || !String(applet.pluginName).startsWith("org.kde.plasma.systemmonitor")) {
                return;
            }
            textFace.applets.push(applet);
            textFace.tries = 0;
            textFace.restart();
        }
    }
    // Network Speed widgets added before the coloured arrows (builds 919 and
    // 920) carry Text Only with the plain arrows; move those on as well.
    Timer {
        interval: 2000
        running: root.containment !== null
        onTriggered: {
            const applets = root.containment?.plasmoid?.applets ?? [];
            for (const applet of applets) {
                if (String(applet.pluginName) === "org.kde.plasma.systemmonitor.net") {
                    textFace.applets.push(applet);
                }
            }
            textFace.tries = 0;
            textFace.restart();
        }
    }
    Timer {
        id: textFace
        property var applets: []
        property int tries: 0
        readonly property string netFace: "org.wildos.ksysguard.colourtext"
        // The face controller is made once the widget has loaded its preset.
        interval: 300
        onTriggered: {
            if (++tries > 20) {
                applets = [];
                return;
            }
            const waiting = [];
            for (const applet of applets) {
                const face = applet.faceController;
                const net = String(applet.pluginName) === "org.kde.plasma.systemmonitor.net";
                if (!face) {
                    waiting.push(applet);
                } else if (face.faceId === "org.kde.ksysguard.linechart") {
                    face.faceId = net ? netFace : "org.kde.ksysguard.textonly";
                    if (net) {
                        netArrows(face);
                    }
                } else if (net && face.faceId === "org.kde.ksysguard.textonly"
                           && face.sensorLabels["network/all/download"] === "↓") {
                    face.faceId = netFace;
                    netArrows(face);
                }
            }
            applets = waiting;
            if (waiting.length > 0) {
                restart();
            }
        }
        // Arrows read at a glance in any language, where "Download Rate"
        // pushed the numbers along the bar. Blue and orange, bold, tell them
        // apart on light and dark glass alike.
        function netArrows(face) {
            face.sensorLabels = {
                "network/all/download": "↓",
                "network/all/upload": "↑"
            };
            face.sensorColors = {
                "network/all/download": "#2f9bff",
                "network/all/upload": "#ff8a2f"
            };
        }
    }

    Repeater {
        model: root.pillRects
        delegate: Item {
            id: pill
            required property rect modelData
            x: modelData.x
            y: modelData.y
            width: modelData.width
            height: modelData.height

            // The design's 0 16px 40px shadow, cut away under the glass so it
            // cannot darken the translucent pill. The panel window ends at
            // the pill's top edge, so only the part below and beside shows.
            // A docked bar sits on the screen edge and has none.
            Item {
                id: shadowLayer
                anchors.fill: parent
                anchors.margins: -48
                visible: false
                Rectangle {
                    id: shadowSource
                    x: 48
                    y: 48
                    width: pill.width
                    height: pill.height
                    radius: root.pillRadius
                    color: "black"
                    visible: false
                }
                DropShadow {
                    anchors.fill: shadowSource
                    source: shadowSource
                    transparentBorder: true
                    verticalOffset: 16
                    radius: 40
                    samples: 81
                    color: UI.Style.taskbarShadow
                }
            }
            Item {
                id: shadowMask
                anchors.fill: shadowLayer
                visible: false
                Rectangle {
                    x: 48
                    y: 48
                    width: pill.width
                    height: pill.height
                    radius: root.pillRadius
                    color: "black"
                }
            }
            OpacityMask {
                visible: !root.docked
                anchors.fill: shadowLayer
                source: shadowLayer
                maskSource: shadowMask
                invert: true
            }

            Rectangle {
                visible: !root.docked
                anchors.fill: parent
                radius: root.pillRadius
                color: UI.Style.taskbarFloating
                border.width: 1
                border.color: UI.Style.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(46 / 255, 48 / 255, 52 / 255, 0.09)
            }
            // The inset 0 1px 0 highlight along the top, inside the border.
            // Light pills only: on dark Mica it reads as a glass tell.
            Rectangle {
                visible: !root.docked && !UI.Style.dark
                x: root.pillRadius
                y: 1
                width: parent.width - root.pillRadius * 2
                height: 1
                color: UI.Style.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(1, 1, 1, 0.7)
            }

            // Docked: the bar fills its edge of the screen, with a hairline
            // along the edge that faces the desktop.
            Rectangle {
                visible: root.docked
                anchors.fill: parent
                color: UI.Style.taskbarDocked
            }
            Rectangle {
                visible: root.docked
                x: root.verticalPanel && root.leftEdge ? parent.width - 1 : 0
                y: !root.verticalPanel && root.topEdge ? parent.height - 1 : 0
                width: root.verticalPanel ? 1 : parent.width
                height: root.verticalPanel ? parent.height : 1
                color: UI.Style.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(46 / 255, 48 / 255, 52 / 255, 0.10)
            }
        }
    }

    property bool floatingPrefix: floatingPanelSvg.usedPrefix === "floating"
    readonly property bool verticalPanel: containment?.plasmoid?.formFactor === PlasmaCore.Types.Vertical

    readonly property real spacingAtMinSize: Math.floor(Math.max(1, panel.thickness - Kirigami.Units.iconSizes.smallMedium)/2)
    KSvg.FrameSvgItem {
        id: thickPanelSvg
        visible: false
        prefix: 'thick'
        imagePath: "widgets/panel-background"
    }
    KSvg.FrameSvgItem {
        id: floatingPanelSvg
        visible: false
        prefix: ['floating', '']
        imagePath: "widgets/panel-background"
    }

    readonly property bool rightEdge: containment?.plasmoid?.location === PlasmaCore.Types.RightEdge
    readonly property bool bottomEdge: containment?.plasmoid?.location === PlasmaCore.Types.BottomEdge

    readonly property int bottomFloatingPadding: Math.round(fixedBottomFloatingPadding * floatingness)
    readonly property int leftFloatingPadding: Math.round(fixedLeftFloatingPadding * floatingness)
    readonly property int rightFloatingPadding: Math.round(fixedRightFloatingPadding * floatingness)
    readonly property int topFloatingPadding: Math.round(fixedTopFloatingPadding * floatingness)


    // NOTE: Many of the properties in this file are accessed directly in C++ PanelView!
    // If you change these, make sure to also correct the related code in panelview.cpp.
    readonly property int fixedBottomFloatingPadding: floating && (floatingPrefix ? floatingPanelSvg.fixedMargins.bottom : 8)
    readonly property int fixedLeftFloatingPadding: floating && (floatingPrefix ? floatingPanelSvg.fixedMargins.left   : 8)
    readonly property int fixedRightFloatingPadding: floating && (floatingPrefix ? floatingPanelSvg.fixedMargins.right  : 8)
    readonly property int fixedTopFloatingPadding: floating && (floatingPrefix ? floatingPanelSvg.fixedMargins.top    : 8)

    // Upright, the rail keeps a tenth of its width clear above Start and
    // below the clock, as the design does; the theme's padding does not
    // follow the bar's size.
    readonly property int railPadding: Math.round(pillHeight * 0.1)
    readonly property int topPadding: topBar ? 0 : usePills && verticalPanel ? railPadding : Math.round(Math.min(thickPanelSvg.fixedMargins.top + Kirigami.Units.smallSpacing, spacingAtMinSize));
    readonly property int bottomPadding: topBar || (usePills && verticalPanel && WildOS.TaskbarStyle.showDesktop) ? 0 : usePills && verticalPanel ? railPadding : Math.round(Math.min(thickPanelSvg.fixedMargins.bottom + Kirigami.Units.smallSpacing, spacingAtMinSize));
    readonly property int leftPadding: topBar ? 0 : Math.round(Math.min(thickPanelSvg.fixedMargins.left + Kirigami.Units.smallSpacing, spacingAtMinSize));
    // Plasma's panel moves every pointer event inside these paddings onto
    // the nearest widget, so the show desktop sliver in the last 8 px would
    // never see the pointer. With the sliver on, nothing is padded there.
    readonly property int rightPadding: topBar || (usePills && !verticalPanel && WildOS.TaskbarStyle.showDesktop) ? 0 : Math.round(Math.min(thickPanelSvg.fixedMargins.right + Kirigami.Units.smallSpacing, spacingAtMinSize));

    readonly property int minPanelHeight: translucentItem.minimumDrawingHeight
    readonly property int minPanelWidth: translucentItem.minimumDrawingWidth

    // This value is read from panelview.cpp which needs it to decide which border should be enabled
    property real topShadowMargin: -floatingTranslucentItem.y
    property real leftShadowMargin: -floatingTranslucentItem.x
    property real rightShadowMargin: -(width - floatingTranslucentItem.width - floatingTranslucentItem.x)
    property real bottomShadowMargin: -(height - floatingTranslucentItem.height - floatingTranslucentItem.y)

    // The top bar's blur covers exactly the bar; a Clear bar has none (its
    // background hints, below).
    property var panelMask: topBar ? WildOS.PillMask.region([Qt.rect(0, 0, width, height)], 0)
        : usePills ? WildOS.PillMask.region(pillRects, pillRadius) : floatingness === 0 ? (panelOpacity === 1 ? opaqueItem.mask : translucentItem.mask) : (panelOpacity === 1 ? floatingOpaqueItem.mask : floatingTranslucentItem.mask)

    // The point is read from panelview.cpp and is used as an offset for the mask
    readonly property point floatingTranslucentItemOffset: Qt.point(floatingTranslucentItem.x, floatingTranslucentItem.y)

    TaskManager.VirtualDesktopInfo {
        id: virtualDesktopInfo
    }

    TaskManager.ActivityInfo {
        id: activityInfo
    }

    // We need to have a little gap between the raw visibleWindowsModel count
    // and actually determining if a window is touching.
    // This is because certain dialog windows start off with a position of (screenwidth/2, screenheight/2)
    // and they register as "touching" in the split-second before KWin can place them correctly.
    // This avoids the panel flashing if it is auto-hide etc and such a window is shown.
    // Examples of such windows: properties of a file on desktop, or portal "open with" dialog
    property bool touchingWindow: false
    property bool touchingWindowDirect: visibleWindowsModel.count > 0
    property bool showingDesktop: KWindowSystem.showingDesktop
    Timer {
        id: touchingWindowDebounceTimer
        interval: 10  // ms, I find that this value is enough while not causing unresponsiveness while dragging windows close
        onTriggered: root.touchingWindow = !KWindowSystem.showingDesktop && root.touchingWindowDirect
    }
    onTouchingWindowDirectChanged: touchingWindowDebounceTimer.start()
    onShowingDesktopChanged: touchingWindowDebounceTimer.start()

    TaskManager.TasksModel {
        id: visibleWindowsModel
        filterByVirtualDesktop: true
        filterByActivity: true
        filterByScreen: false
        filterByRegion: TaskManager.RegionFilterMode.Intersect
        filterHidden: true
        filterMinimized: true

        screenGeometry: panel.screenGeometry
        virtualDesktop: virtualDesktopInfo.currentDesktop
        activity: activityInfo.currentActivity

        groupMode: TaskManager.TasksModel.GroupDisabled

        Binding on regionGeometry {
            delayed: true
            value: panel.width, panel.height, panel.x, panel.y, panel.dogdeGeometryByDistance(panel.visibilityMode === Panel.Global.DodgeWindows ? -1 : 1) // +1 is for overlap detection, -1 is for snapping to panel
        }
    }

    Connections {
        target: root.containment?.plasmoid ?? null
        function onActivated() {
            if (root.containment.plasmoid.status === PlasmaCore.Types.AcceptingInputStatus) {
                root.containment.plasmoid.status = PlasmaCore.Types.PassiveStatus;
            } else {
                root.containment.plasmoid.status = PlasmaCore.Types.AcceptingInputStatus;
            }
        }
    }

    // Floatingness is a value in [0, 1] that's multiplied to the floating margin; 0: not floating, 1: floating, between 0 and 1: animation between the two states
    readonly property int floatingnessAnimationDuration: Kirigami.Units.longDuration
    property double floatingnessTarget: 0.0 // The animation is handled in panelview.cpp for efficiency
    property double floatingness: 0.0

    // PanelOpacity is a value in [0, 1] that's used as the opacity of the opaque elements over the transparent ones; values between 0 and 1 are used for animations
    property double panelOpacity
    Behavior on panelOpacity {
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing: UI.Style.easeOut
        }
    }

    KSvg.FrameSvgItem {
        id: translucentItem
        visible: floatingness === 0 && panelOpacity !== 1
        enabledBorders: panel.enabledBorders
        anchors.fill: floatingTranslucentItem
        imagePath: root.usePills || root.topBar || containment?.plasmoid?.backgroundHints === PlasmaCore.Types.NoBackground ? "" : "widgets/panel-background"
    }
    KSvg.FrameSvgItem {
        id: floatingTranslucentItem
        visible: floatingness !== 0 && panelOpacity !== 1
        x: root.rightEdge ? fixedLeftFloatingPadding + fixedRightFloatingPadding * (1 - floatingness) : leftFloatingPadding
        y: root.bottomEdge ? fixedTopFloatingPadding + fixedBottomFloatingPadding * (1 - floatingness) : topFloatingPadding
        width: verticalPanel ? panel.thickness : parent.width - leftFloatingPadding - rightFloatingPadding
        height: verticalPanel ? parent.height - topFloatingPadding - bottomFloatingPadding : panel.thickness

        imagePath: root.usePills || root.topBar || containment?.plasmoid?.backgroundHints === PlasmaCore.Types.NoBackground ? "" : "widgets/panel-background"
    }
    KSvg.FrameSvgItem {
        id: floatingOpaqueItem
        visible: floatingness !== 0 && panelOpacity !== 0
        opacity: panelOpacity
        anchors.fill: floatingTranslucentItem
        imagePath: root.usePills || root.topBar || containment?.plasmoid?.backgroundHints === PlasmaCore.Types.NoBackground ? "" : "solid/widgets/panel-background"
    }
    KSvg.FrameSvgItem {
        id: opaqueItem
        visible: panelOpacity !== 0 && floatingness === 0
        opacity: panelOpacity
        enabledBorders: panel.enabledBorders
        anchors.fill: floatingTranslucentItem
        imagePath: root.usePills || root.topBar || containment?.plasmoid?.backgroundHints === PlasmaCore.Types.NoBackground ? "" : "solid/widgets/panel-background"
    }

    Keys.onEscapePressed: {
        root.parent.focus = false
    }

    property bool isOpaque: panel.opacityMode === Panel.Global.Opaque
    property bool isTransparent: panel.opacityMode === Panel.Global.Translucent
    property bool isAdaptive: panel.opacityMode === Panel.Global.Adaptive
    property bool floating: panel.floating
    property bool hasCompositing: KWindowSystem.isPlatformX11 ? KX11Extras.compositingActive : true
    readonly property bool screenCovered: touchingWindow && panel.visibilityMode == Panel.Global.NormalPanel
    property var stateTriggers: [floating, screenCovered, isOpaque, isAdaptive, isTransparent, hasCompositing, containment, topBar]
    onStateTriggersChanged: {
        // The pills stay glass and keep their place whether or not a window
        // touches the panel, as the Windows taskbar does; so does the top bar.
        if (usePills || topBar) {
            panelOpacity = 0
            floatingnessTarget = 0
            if (containment) {
                containment.plasmoid.containmentDisplayHints &= ~(PlasmaCore.Types.ContainmentPrefersOpaqueBackground | PlasmaCore.Types.ContainmentPrefersFloatingApplets)
            }
            return
        }
        let opaqueApplets = false
        let floatingApplets = false
        if ((!floating || screenCovered) && (isOpaque || (screenCovered && isAdaptive))) {
            panelOpacity = 1
            opaqueApplets = true
            floatingnessTarget = 0
        } else if ((!floating || screenCovered) && (isTransparent || (!screenCovered && isAdaptive))) {
            panelOpacity = 0
            floatingnessTarget = 0
        } else if ((floating && !screenCovered) && (isTransparent || isAdaptive)) {
            panelOpacity = 0
            floatingnessTarget = 1
            floatingApplets = true
        } else if (floating && !screenCovered && isOpaque) {
            panelOpacity = 1
            opaqueApplets = true
            floatingnessTarget = 1
            floatingApplets = true
        }
        if (!KWindowSystem.isPlatformWayland && !KX11Extras.compositingActive) {
            opaqueApplets = false
            panelOpacity = 0
        }
        // Not using panelOpacity to check as it has a NumberAnimation, and it will thus
        // be still read as the initial value here, before the animation starts.
        if (containment) {
            if (opaqueApplets) {
                containment.plasmoid.containmentDisplayHints |= PlasmaCore.Types.ContainmentPrefersOpaqueBackground
            } else {
                containment.plasmoid.containmentDisplayHints &= ~PlasmaCore.Types.ContainmentPrefersOpaqueBackground
            }
            if (floatingApplets) {
                containment.plasmoid.containmentDisplayHints |= PlasmaCore.Types.ContainmentPrefersFloatingApplets
            } else {
                containment.plasmoid.containmentDisplayHints &= ~PlasmaCore.Types.ContainmentPrefersFloatingApplets
            }
        }
    }

    function adjustPrefix() {
        if (!containment) {
            return "";
        }
        var pre;
        switch (containment.plasmoid.location) {
        case PlasmaCore.Types.LeftEdge:
            pre = "west";
            break;
        case PlasmaCore.Types.TopEdge:
            pre = "north";
            break;
        case PlasmaCore.Types.RightEdge:
            pre = "east";
            break;
        case PlasmaCore.Types.BottomEdge:
            pre = "south";
            break;
        default:
            pre = "";
            break;
        }
        translucentItem.prefix = opaqueItem.prefix = floatingTranslucentItem.prefix = floatingOpaqueItem.prefix = [pre, ""];
    }

    onContainmentChanged: {
        if (!containment) {
            return;
        }
        containment.parent = containmentParent;
        containment.visible = true;
        containment.anchors.fill = containmentParent;
        containment.plasmoid.locationChanged.connect(adjustPrefix);
        adjustPrefix();
        updateKind();
        pillTimer.restart();
    }

    Binding {
        target: panel
        property: "length"
        when: containment
        value: {
            if (!containment) {
                return;
            }
            if (verticalPanel) {
                if (containment.Layout.fillHeight) {
                    if (panel.lengthMode == Panel.Global.Custom) {
                        return panel.maximumHeight
                    } else {
                        return panel.screenGeometry.height
                    }
                }
                return containment.Layout.preferredHeight
            } else {
                if (containment.Layout.fillWidth) {
                    if (panel.lengthMode == Panel.Global.Custom) {
                        return panel.maximumWidth
                    } else {
                        return panel.screenGeometry.width
                    }
                }
                return containment.Layout.preferredWidth
            }
        }
        restoreMode: Binding.RestoreBinding
    }

    Binding {
        target: panel
        property: "backgroundHints"
        when: containment
        value: {
            if (!containment) {
                return;
            }

            return root.topBarClear ? PlasmaCore.Types.NoBackground : containment.plasmoid.backgroundHints;
        }
        restoreMode: Binding.RestoreBinding
    }

    KSvg.FrameSvgItem {

        Accessible.name: i18n("Panel Focus Indicator")

        x: root.verticalPanel || !panel.activeFocusItem
            ? translucentItem.x
            : Math.max(panel.activeFocusItem.Kirigami.ScenePosition.x, panel.activeFocusItem.Kirigami.ScenePosition.x)
        y: root.verticalPanel && panel.activeFocusItem
            ? Math.max(panel.activeFocusItem.Kirigami.ScenePosition.y, panel.activeFocusItem.Kirigami.ScenePosition.y)
            : translucentItem.y

        width: panel.activeFocusItem
            ? (root.verticalPanel ? translucentItem.width : Math.min(panel.activeFocusItem.width, panel.activeFocusItem.width))
            : 0
        height: panel.activeFocusItem
            ? (root.verticalPanel ?  Math.min(panel.activeFocusItem.height, panel.activeFocusItem.height) : translucentItem.height)
            : 0

        // The top bar draws its own focus on the item the keyboard is on.
        visible: !root.topBar && panel.active && panel.activeFocusItem

        imagePath: "widgets/tabbar"
        prefix: {
            if (!root.containment) {
                return "";
            }
            var prefix = ""
            switch (root.containment.plasmoid.location) {
                case PlasmaCore.Types.LeftEdge:
                    prefix = "west-active-tab";
                    break;
                case PlasmaCore.Types.TopEdge:
                    prefix = "north-active-tab";
                    break;
                case PlasmaCore.Types.RightEdge:
                    prefix = "east-active-tab";
                    break;
                default:
                    prefix = "south-active-tab";
            }
            if (!hasElementPrefix(prefix)) {
                prefix = "active-tab";
            }
            return prefix;
        }
    }
    Item {
        id: containmentParent
        anchors.centerIn: root.usePills || root.topBar ? undefined : (isOpaque ? floatingOpaqueItem : floatingTranslucentItem)
        // In pill mode the widgets sit in the pills' band: 62 px floating,
        // with the 14 px gap to the screen edge below it (above it when the
        // taskbar is at the top), or the whole 52 px docked bar. The top bar
        // fills its panel.
        x: root.usePills ? root.pillLeft : 0
        y: root.usePills ? root.pillTop : 0
        width: root.topBar ? root.width : root.verticalPanel ? (root.usePills ? root.pillHeight : panel.thickness) : root.width - fixedLeftFloatingPadding - fixedRightFloatingPadding
        height: root.topBar ? root.height : root.verticalPanel ? (root.usePills ? root.height : root.height - fixedBottomFloatingPadding - fixedTopFloatingPadding) : (root.usePills ? root.pillHeight : panel.thickness)
    }

    // Wild OS: a right click on the taskbar's empty space (around the pills,
    // on a spacer, between app buttons) opens the taskbar menu of
    // MenusShell.dc in place of Plasma's widget menu. A press on any other
    // widget is passed on, so app buttons, Start and the status icons keep
    // their own menus.
    function emptyAt(x: real, y: real): bool {
        const layout = containment?.layoutManager?.layout;
        if (!layout) {
            return true;
        }
        for (const child of Array.from(layout.children)) {
            if (!child.visible || !child.applet) {
                continue;
            }
            const p = child.mapFromItem(root, x, y);
            if (p.x < 0 || p.y < 0 || p.x >= child.width || p.y >= child.height) {
                continue;
            }
            const plugin = child.applet.plasmoid?.pluginName;
            if (plugin === "org.kde.plasma.panelspacer" || plugin === "org.wildos.divider") {
                return true;
            }
            if (plugin !== "org.wildos.tasks") {
                return false;
            }
            // In the taskbar apps widget only the gaps are empty; each app
            // button carries its launcher keys.
            let item = child.applet;
            let q = item.mapFromItem(root, x, y);
            while (item) {
                if (item.launchKeys !== undefined) {
                    return false;
                }
                const next = item.childAt(q.x, q.y);
                if (!next) {
                    break;
                }
                q = item.mapToItem(next, q.x, q.y);
                item = next;
            }
            return true;
        }
        return true;
    }

    // Resizing by dragging the bar's inner edge (its top edge along the
    // bottom of the screen, the side facing the desktop on the left or
    // right): within 5 px of it the pointer becomes a resize arrow and a
    // short grip shows. The bar follows the
    // pointer between 34 and 74 px, a label above it names the size it will
    // land on, and on release it settles on the nearest of the three.
    // Settings > Personalisation > Taskbar turns it off.
    MouseArea {
        id: edgeDrag
        z: 10
        visible: root.usePills && root.settled && WildOS.TaskbarStyle.edgeResize
        x: !root.verticalPanel ? 0 : root.leftEdge ? root.pillLeft + root.pillHeight - width : root.pillLeft
        y: root.verticalPanel ? 0 : root.topEdge ? root.pillTop + root.pillHeight - height : root.pillTop
        width: root.verticalPanel ? 5 : root.width
        height: root.verticalPanel ? root.height : 5
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        cursorShape: root.verticalPanel ? Qt.SizeHorCursor : Qt.SizeVerCursor
        preventStealing: true
        // From the pointer to the screen edge the bar sits on, in the
        // docked bar's px: the panel is anchored to that edge, so this
        // holds while the panel itself grows and shrinks under the drag.
        function heightAt(mouseX: real, mouseY: real): real {
            const p = mapToItem(root, mouseX, mouseY);
            const reach = root.verticalPanel ? (root.leftEdge ? p.x : root.width - p.x)
                : root.topEdge ? p.y : root.height - p.y;
            return root.docked ? reach : (reach - 14) * 52 / 62;
        }
        onPressed: mouse => {
            WildOS.TaskbarStyle.startDrag();
            sizeLabel.open();
        }
        onPositionChanged: mouse => {
            if (pressed) {
                WildOS.TaskbarStyle.dragTo(heightAt(mouse.x, mouse.y));
            }
        }
        onReleased: {
            sizeLabel.close();
            WildOS.TaskbarStyle.endDrag();
        }
        onCanceled: {
            sizeLabel.close();
            WildOS.TaskbarStyle.endDrag();
        }

        Rectangle {
            readonly property bool shown: edgeDrag.containsMouse || edgeDrag.pressed
            x: !root.verticalPanel ? Math.round((parent.width - width) / 2) : root.leftEdge ? parent.width - 4 : 1
            y: root.verticalPanel ? Math.round((parent.height - height) / 2) : root.topEdge ? parent.height - 4 : 1
            width: root.verticalPanel ? 3 : 44
            height: root.verticalPanel ? 44 : 3
            radius: 1.5
            color: UI.Style.dark ? "#ffffff" : UI.Style.ink
            opacity: shown ? 0.75 : 0
            Behavior on opacity {
                NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut }
            }
        }
    }

    T.Popup {
        id: sizeLabel
        popupType: T.Popup.Window
        closePolicy: T.Popup.NoAutoClose
        x: !root.verticalPanel ? Math.round((root.width - width) / 2)
            : root.leftEdge ? root.pillLeft + root.pillHeight + 12 : root.pillLeft - 12 - width
        y: root.verticalPanel ? Math.round((root.height - height) / 2)
            : root.topEdge ? root.pillTop + root.pillHeight + 12 : root.pillTop - 12 - height
        padding: 0
        background: Rectangle {
            radius: 8
            color: UI.Style.dark ? "#262a35" : "#ffffff"
            border.width: 1
            border.color: UI.Style.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(46 / 255, 48 / 255, 52 / 255, 0.12)
        }
        contentItem: UI.Label {
            leftPadding: 12
            rightPadding: 12
            topPadding: 6
            bottomPadding: 6
            text: WildOS.TaskbarStyle.sizeName(WildOS.TaskbarStyle.nearest(WildOS.TaskbarStyle.height))
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.usePills
        acceptedButtons: Qt.RightButton
        onPressed: mouse => mouse.accepted = root.emptyAt(mouse.x, mouse.y)
        onClicked: mouse => root.openTaskbarMenu(mouse.x, mouse.y)
    }

    // Clicks between the screen edge and a leading Start go to Start: the
    // left button opens or closes it, the right one gives its Win+X menu.
    MouseArea {
        id: startCorner
        property Item start: null
        property int reach: 0
        readonly property Item button: start?.compactRepresentationItem ?? null
        enabled: root.usePills && start !== null && reach > 0
        visible: enabled
        x: 0
        y: 0
        width: root.verticalPanel ? root.width : reach
        height: root.verticalPanel ? reach : root.height
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        Accessible.ignored: true

        // As on the button itself: a click that closes Start takes its focus
        // first, so the state at press time decides. With no window open the
        // popup can already have shut on that same press (the panel takes
        // focus before the press reaches here), so a close just before it
        // counts as open.
        property bool wasExpanded: false
        property double closedAt: 0
        Connections {
            target: startCorner.start
            function onExpandedChanged(): void {
                if (!startCorner.start.expanded) {
                    startCorner.closedAt = Date.now();
                }
            }
        }
        onPressed: mouse => {
            if (mouse.button === Qt.LeftButton) {
                wasExpanded = start.expanded || Date.now() - closedAt < 250;
            }
        }
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton) {
                if (button && typeof button.openShortcutMenu === "function") {
                    button.openShortcutMenu(false);
                }
            } else {
                start.expanded = !wasExpanded;
            }
        }
    }

    // Show desktop, as on Windows: the last 8 px of the bar (its bottom end
    // when it stands on the left or right), down to the screen's corner
    // pixel, so a flick of the pointer into the corner finds
    // it. Clicking minimises every window and clicking again brings the same
    // windows back (the wildos_gestures KWin effect, also on Win+D).
    // With peek on, resting the pointer there fades the windows out until it
    // moves away, and a click while peeking minimises them. Settings >
    // Personalisation > Taskbar turns both on and off (wildosrc [Taskbar]).
    MouseArea {
        id: showDesktopCorner
        visible: root.usePills && WildOS.TaskbarStyle.showDesktop
        x: root.verticalPanel ? 0 : root.width - width
        y: root.verticalPanel ? root.height - height : 0
        width: root.verticalPanel ? root.width : 8
        height: root.verticalPanel ? 8 : root.height
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Show the desktop")

        // The desktop is showing because of a peek, so leaving undoes it.
        property bool peeking: false
        property var pendingToggle: null

        onContainsMouseChanged: {
            if (containsMouse) {
                if (WildOS.TaskbarStyle.peek && !KWindowSystem.showingDesktop) {
                    peekTimer.restart();
                }
                return;
            }
            peekTimer.stop();
            if (peeking) {
                peeking = false;
                KWindowSystem.showingDesktop = false;
            }
        }
        onClicked: {
            peekTimer.stop();
            if (!peeking) {
                root.toggleDesktop();
                return;
            }
            // The peek ends once the windows are minimised, so they stay
            // out of sight rather than fading back first.
            peeking = false;
            // Held here so the reply is not collected before it arrives.
            pendingToggle = root.toggleDesktop();
            pendingToggle.finished.connect(() => {
                KWindowSystem.showingDesktop = false;
                pendingToggle = null;
            });
        }
        onVisibleChanged: {
            if (!visible && peeking) {
                peeking = false;
                KWindowSystem.showingDesktop = false;
            }
        }

        // Windows waits about half a second before peeking, so passing
        // through the corner on the way somewhere does nothing.
        Timer {
            id: peekTimer
            interval: 500
            onTriggered: {
                showDesktopCorner.peeking = true;
                KWindowSystem.showingDesktop = true;
            }
        }
        Connections {
            target: root
            function onShowingDesktopChanged() {
                if (!root.showingDesktop) {
                    showDesktopCorner.peeking = false;
                }
            }
        }

        // A hairline on its left edge while the pointer is on it, so it can
        // be found, and nothing otherwise. Floating, the status pill's edge
        // can reach into the sliver, so the line sits nearer the screen edge.
        Rectangle {
            visible: showDesktopCorner.containsMouse
            x: root.verticalPanel ? root.pillLeft + Math.round((root.pillHeight - width) / 2) : root.docked ? 0 : 5
            y: root.verticalPanel ? (root.docked ? 0 : 2) : Math.round((root.pillHeight - height) / 2)
            width: root.verticalPanel ? 24 : 1
            height: root.verticalPanel ? 1 : 24
            color: UI.Style.dark ? Qt.rgba(1, 1, 1, 0.35) : Qt.rgba(46 / 255, 48 / 255, 52 / 255, 0.35)
        }
    }

    // Docked windows' trail (Settings > System > Multitasking > Windows):
    // inside a group, the way back out at the left of the bar, a step out
    // button and then Desktop and each group's name. It is not there at the
    // top level, so the bar looks as it always has until a group is used.
    // Along the bottom it starts where the empty space before Start does;
    // upright there is no room for names and the step out button sits in
    // the space between the apps and the status icons.
    readonly property var trailNames: WildOS.DockedTrail.trails[screenName] || []
    readonly property bool trailShown: !topBar && kindKnown && trailNames.length > 1
    property int trailHot: -1

    function spacerItems(): var {
        const layout = containment?.layoutManager?.layout;
        if (!layout) {
            return [];
        }
        return Array.from(layout.children).filter(c => c.applet?.plasmoid?.pluginName === "org.kde.plasma.panelspacer" && c.visible);
    }

    // Where the trail starts: the empty space before Start when the apps
    // are centred, else the space after them.
    function trailOrigin(): point {
        const spacers = spacerItems();
        if (verticalPanel) {
            const s = spacers.length > 1 ? spacers[1] : spacers[0];
            if (!s) {
                return Qt.point(pillLeft, height / 2);
            }
            const p = s.mapToItem(root, 0, 0);
            return Qt.point(pillLeft, p.y + s.height / 2);
        }
        let s = spacers[0];
        if (s && s.width < 120 && spacers.length > 1) {
            s = spacers[1];
        }
        const p = s ? s.mapToItem(root, 0, 0) : Qt.point(0, 0);
        return Qt.point((s ? p.x : 0) + 12, pillTop + pillHeight / 2);
    }

    function publishTrail(): void {
        if (!trailShown) {
            WildOS.DockedTrail.setGeometry(screenName, width, height, []);
            return;
        }
        const rects = [];
        for (let i = 0; i < trailRow.children.length; i++) {
            const c = trailRow.children[i];
            if (c.level === undefined || !c.visible) {
                continue;
            }
            const p = c.mapToItem(null, 0, 0);
            rects.push({ x: p.x, y: p.y, width: c.width, height: c.height, level: c.level });
        }
        WildOS.DockedTrail.setGeometry(screenName, root.Window.width, root.Window.height, rects);
    }

    Timer {
        id: trailPublish
        interval: 50
        onTriggered: root.publishTrail()
    }
    onTrailNamesChanged: trailPublish.restart()
    // The bar already has its own size handlers.
    Connections {
        target: root
        function onWidthChanged(): void {
            trailPublish.restart();
        }
        function onHeightChanged(): void {
            trailPublish.restart();
        }
    }

    Connections {
        target: WildOS.DockedTrail
        function onHot(screen: string, index: int): void {
            if (screen === root.screenName) {
                root.trailHot = index;
            }
        }
    }

    Item {
        id: trail
        z: 9
        visible: root.trailShown
        readonly property point origin: root.trailShown ? root.trailOrigin() : Qt.point(0, 0)
        x: root.verticalPanel ? origin.x + (root.pillHeight - width) / 2 : origin.x
        y: Math.round(origin.y - height / 2)
        width: trailRow.width + (root.docked ? 0 : 12)
        height: 36
        onXChanged: trailPublish.restart()
        onYChanged: trailPublish.restart()

        // Floating, the trail is a pill of its own like the others.
        Rectangle {
            anchors.fill: parent
            visible: !root.docked
            radius: height / 2
            color: UI.Style.taskbarFloating
            border.width: 1
            border.color: UI.Style.borderGlass
        }

        Row {
            id: trailRow
            anchors.centerIn: parent
            spacing: 2
            onWidthChanged: trailPublish.restart()

            TrailButton {
                level: root.trailNames.length - 2
                iconName: "step-out"
                label: qsTr("Step out")
            }
            Repeater {
                model: root.verticalPanel ? [] : root.trailNames
                delegate: Row {
                    id: crumb
                    required property string modelData
                    required property int index
                    readonly property int level: index
                    spacing: 2
                    UI.Label {
                        visible: crumb.index > 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: "›"
                        color: UI.Style.inkSubtle
                        font.pixelSize: 13
                    }
                    TrailButton {
                        level: crumb.index
                        text: crumb.modelData
                        current: crumb.index === root.trailNames.length - 1
                    }
                }
            }
        }
    }

    component TrailButton: Rectangle {
        id: crumbButton

        property int level: 0
        property string text
        property string iconName
        property string label: text
        property bool current: false
        readonly property bool hot: buttonArea.containsMouse || root.trailHot === level && !iconName

        width: content.width + 18
        height: 30
        radius: 7
        color: hot && !current ? UI.Style.surfaceHover : "transparent"

        Row {
            id: content
            anchors.centerIn: parent
            spacing: 6
            UI.Icon {
                visible: crumbButton.iconName !== ""
                anchors.verticalCenter: parent.verticalCenter
                name: crumbButton.iconName
                size: 14
                strokeWidth: 2.4
                color: crumbButton.hot ? UI.Style.ink : UI.Style.iconMuted
            }
            UI.Label {
                visible: crumbButton.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: crumbButton.text
                font.pixelSize: 13
                font.weight: crumbButton.current ? UI.Style.weightMedium : UI.Style.weightRegular
                color: crumbButton.current || crumbButton.hot ? UI.Style.ink : UI.Style.inkMuted
                width: Math.min(implicitWidth, 180)
                elide: Text.ElideRight
            }
        }
        MouseArea {
            id: buttonArea
            anchors.fill: parent
            hoverEnabled: true
            enabled: !crumbButton.current
            onClicked: WildOS.DockedTrail.stepTo(root.screenName, crumbButton.level)
        }
        UI.Tooltip {
            visible: buttonArea.containsMouse && crumbButton.iconName !== ""
            text: crumbButton.label
            ownWindow: true
        }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    // The same as Win+D: runs the wildos_gestures KWin effect's
    // shortcut through the global shortcut service.
    function toggleDesktop(): var {
        return DBus.SessionBus.asyncCall({
            service: "org.kde.kglobalaccel",
            path: "/component/kwin",
            iface: "org.kde.kglobalaccel.Component",
            member: "invokeShortcut",
            arguments: [new DBus.string("Wild OS show desktop")],
        });
    }

    function openTaskbarMenu(x: real, y: real): void {
        const entries = [];
        if (taskManagerEntry.count > 0) {
            entries.push({ text: qsTr("Task Manager"), icon: "menu-task-manager", shortcut: qsTr("Ctrl+Shift+Esc"),
                run: () => WildOS.AppLauncher.start(root, "org.wildos.taskmanager", ["wildos-taskmanager"]) });
            entries.push({ separator: true });
        }
        // Top stays listed only for a taskbar already there, so it can be
        // seen and left; Bottom, Left and Right are the three on offer.
        entries.push({ header: qsTr("Where it sits") });
        const edges = [{ edge: "bottom", text: qsTr("Bottom") }];
        if (WildOS.TaskbarStyle.edge === "top") {
            edges.push({ edge: "top", text: qsTr("Top") });
        }
        edges.push({ edge: "left", text: qsTr("Left") }, { edge: "right", text: qsTr("Right") });
        for (const choice of edges) {
            entries.push({ text: choice.text, radio: true, checked: WildOS.TaskbarStyle.edge === choice.edge,
                run: () => WildOS.TaskbarStyle.setEdge(choice.edge) });
        }
        entries.push({ separator: true });
        entries.push({ header: qsTr("Taskbar size") });
        for (const size of [40, 52, 64]) {
            entries.push({ text: WildOS.TaskbarStyle.sizeName(size), radio: true,
                checked: WildOS.TaskbarStyle.size === size,
                run: () => WildOS.TaskbarStyle.setSize(size) });
        }
        if (settingsEntry.count > 0) {
            entries.push({ text: qsTr("Taskbar settings"), icon: "menu-settings",
                run: () => WildOS.AppLauncher.start(root, "org.wildos.settings", ["wildos-settings", "--page", "taskbar"]) });
        }
        entries.push({ separator: true });
        entries.push({ text: qsTr("Show the desktop"), icon: "menu-desktop", shortcut: "Win+D",
            run: () => root.toggleDesktop() });
        taskbarMenu.entries = entries;
        if (WildOS.TaskbarStyle.edge !== "bottom") {
            const at = WildOS.TaskbarStyle.popupPosition(root, taskbarMenu.implicitWidth, taskbarMenu.implicitHeight, x, y);
            taskbarMenu.x = Math.round(at.x);
            taskbarMenu.y = Math.round(at.y);
        } else {
            taskbarMenu.x = Math.round(Math.max(8, Math.min(root.width - taskbarMenu.implicitWidth - 8, x)));
            taskbarMenu.y = -12 - taskbarMenu.implicitHeight;
        }
        taskbarMenu.open();
    }

    UI.Menu {
        id: taskbarMenu
        popupType: T.Popup.Window
        minimumWidth: 280
        maximumWidth: 280
    }

    FolderListModel {
        id: taskManagerEntry
        folder: "file:///usr/share/applications"
        nameFilters: ["org.wildos.taskmanager.desktop"]
        showDirs: false
    }

    FolderListModel {
        id: settingsEntry
        folder: "file:///usr/share/applications"
        nameFilters: ["org.wildos.settings.desktop"]
        showDirs: false
    }
}
