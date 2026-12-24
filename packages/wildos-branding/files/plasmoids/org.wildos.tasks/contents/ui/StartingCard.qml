/*
    SPDX-FileCopyrightText: 2026 Loomra OS <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later

    The Starting card: a small card just above the button of an app that is
    slow to open, with its icon, "Starting <app>" and the Updates orbit
    ring, so a long start never looks like nothing happened. It has no
    buttons, as it is gone within seconds, and the button's own starting
    line keeps moving under it.

    It waits 4 seconds from the start of the launch, or half as long again
    as the app usually takes when that is under 4 seconds (LaunchTimes in
    org.wildos.shell learns this per app). It goes the moment any window of
    the app appears or the launch ends: the button stops starting and its
    Loader lets go of this. It never takes the keyboard and clicks pass
    through it. Beside a rail on the left or right it sits level with the
    button, and below it with the taskbar at the top.
*/

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import WildOS.UI as UI
import org.wildos.overlays

Item {
    id: root

    required property Item button
    required property Item tasksRoot
    required property string desktopId
    property string appName
    property var appIcon

    // From the board: 12 px from the button, 12 / 18 / 12 / 14 padding
    // inside a 1 px edge, a 28 px icon, 12 px apart.
    readonly property int gap: 12
    readonly property int iconSize: 28
    readonly property int orbitSize: 18
    // The shadow (0 18px 44px) is drawn inside the window, round the card.
    readonly property int shadowBlur: 44
    readonly property int shadowDrop: 18
    readonly property int padSide: shadowBlur
    readonly property int padTop: shadowBlur - shadowDrop
    readonly property int padBottom: shadowBlur + shadowDrop

    property double startedAt: 0
    property bool due: false
    // A window of the app ends the start for every button showing it, even
    // one that is still marked as starting a moment longer.
    readonly property bool pending: tasksRoot.launchStarts[desktopId] !== undefined
    readonly property bool shown: due && pending

    readonly property string label: appName.length > 0 ? qsTr("Starting %1").arg(appName) : qsTr("Starting")

    Timer {
        id: wait
        onTriggered: root.due = root.tasksRoot.claimCard(root.desktopId, root)
    }

    Component.onCompleted: {
        startedAt = tasksRoot.launchBegan(desktopId);
        wait.interval = Math.max(0, startedAt + tasksRoot.startingDelay(desktopId) - Date.now());
        wait.start();
    }
    Component.onDestruction: tasksRoot.releaseCard(desktopId, root)

    onShownChanged: {
        if (shown) {
            place();
            card.opacity = 0;
            surface.visible = true;
            fadeIn.restart();
        } else {
            fadeIn.stop();
            surface.visible = false;
        }
    }

    // Centred on the button and kept 8 px inside the screen; beside a rail,
    // level with it.
    function place(): void {
        const rect = tasksRoot.backend.globalRect(button);
        const screen = tasksRoot.tasksModel.screenGeometry;
        const w = card.width;
        const h = card.height;
        let left;
        let top;
        if (Style.vertical) {
            left = Style.leftEdge ? rect.x + rect.width + gap : rect.x - gap - w;
            top = rect.y + rect.height / 2 - h / 2;
            if (screen.height > 0) {
                top = Math.max(screen.y + 8, Math.min(top, screen.y + screen.height - 8 - h));
            }
        } else {
            left = rect.x + rect.width / 2 - w / 2;
            if (screen.width > 0) {
                left = Math.max(screen.x + 8, Math.min(left, screen.x + screen.width - 8 - w));
            }
            top = Style.topEdge ? rect.y + rect.height + gap : rect.y - gap - h;
        }
        placement.marginLeft = Math.round(left - padSide - screen.x);
        placement.marginTop = Math.round(top - padTop - screen.y);
    }

    Connections {
        target: root.button
        enabled: surface.visible
        function onXChanged(): void { root.place(); }
        function onYChanged(): void { root.place(); }
        function onWidthChanged(): void { root.place(); }
        function onHeightChanged(): void { root.place(); }
    }

    // The panel centres the taskbar's buttons, so the whole row moves as
    // other apps come and go.
    Connections {
        target: root.tasksRoot
        enabled: surface.visible
        function onXChanged(): void { root.place(); }
        function onYChanged(): void { root.place(); }
        function onWidthChanged(): void { root.place(); }
        function onHeightChanged(): void { root.place(); }
    }

    Window {
        id: surface

        screen: {
            const screens = Qt.application.screens;
            const g = root.tasksRoot.tasksModel.screenGeometry;
            for (let i = 0; i < screens.length; i++) {
                if (screens[i].virtualX === g.x && screens[i].virtualY === g.y) {
                    return screens[i];
                }
            }
            return screens.length > 0 ? screens[0] : null;
        }
        width: card.width + 2 * root.padSide
        height: card.height + root.padTop + root.padBottom
        color: "transparent"
        flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
            | (placement.wayland ? 0 : Qt.ToolTip)
        title: root.label
        // Shown once placed (onShownChanged).
        visible: false
        onWidthChanged: if (visible) root.place()

        OverlayPlacement {
            id: placement
            window: surface
            edges: OverlayPlacement.Top | OverlayPlacement.Left
            fromScreenEdge: true
            layer: OverlayPlacement.AboveWindows
            keyboard: OverlayPlacement.NoKeyboard
            scope: "wildos-starting"
        }

        Item {
            id: card
            x: root.padSide
            y: root.padTop
            width: Math.ceil(row.implicitWidth) + 2
            height: Math.ceil(row.implicitHeight) + 2
            opacity: 0

            Accessible.role: Accessible.StatusBar
            Accessible.name: root.label

            UI.BoxShadow {
                anchors.fill: parent
                radius: UI.Style.radiusMd
                surfaceColor: UI.Style.glassDialog
                borderWidth: 1
                borderColor: UI.Style.borderGlass
                color: UI.Style.shadowFlyout
                verticalOffset: root.shadowDrop
                blur: 1.0
                blurMax: root.shadowBlur
            }

            Row {
                id: row
                x: 1
                y: 1
                leftPadding: 14
                rightPadding: 18
                topPadding: 12
                bottomPadding: 12
                spacing: 12

                UI.ThemeIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.iconSize
                    height: root.iconSize
                    trim: true
                    source: root.appIcon || "application-x-executable"
                }

                UI.Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, 320)
                    size: 13.5
                    font.weight: UI.Style.weightSemiBold
                    tipWhenTruncated: false
                    text: root.label
                }

                UI.UpdateOrbit {
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.orbitSize
                    height: root.orbitSize
                    color: UI.Style.accent
                    stage: "checking"
                    running: !UI.Style.reducedMotion
                }
            }

            NumberAnimation {
                id: fadeIn
                target: card
                property: "opacity"
                to: 1
                // 150 ms at KDE's normal animation speed; with reduced
                // motion it is simply there.
                duration: UI.Style.reducedMotion ? 0 : Math.round(150 * UI.Style.animationFactor)
                easing: UI.Style.easeOut
            }
        }
    }
}
