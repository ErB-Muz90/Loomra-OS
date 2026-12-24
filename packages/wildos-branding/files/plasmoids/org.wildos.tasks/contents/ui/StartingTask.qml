/*
    SPDX-FileCopyrightText: 2026 Loomra OS <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later

    A button for an app that is still opening but that Plasma's task model
    has let go of. KWin drops its launch feedback, and with it Plasma's
    starting button, as soon as another window is activated, while a slow
    app may still be on its way. wildos-launchd is still waiting for the
    app's window, so the button stays, with
    the same starting line and glow as Task.qml, until the window turns up
    and takes its place.
*/

import QtQuick
import WildOS.UI as UI

import org.kde.kirigami as Kirigami

Item {
    id: starting

    required property var modelData
    required property Item tasksRoot

    // Down the rail on the left or right, where the button narrows along
    // its height instead.
    width: Style.vertical ? Style.button : tasksRoot.buttonWidth
    height: Style.vertical ? tasksRoot.buttonWidth : Style.button

    readonly property bool reducedMotion: Kirigami.Units.longDuration <= 1

    Accessible.role: Accessible.Button
    Accessible.name: modelData.name || modelData.desktopId
    Accessible.description: qsTr("Starting")

    HoverHandler {
        id: hover
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: Style.highlightInset
        radius: Style.highlightRadius
        // Fades in on hover and clears at once, so moving along a list
        // never lights two items. It comes before the colour so it sees
        // the change in hover first.
        Behavior on color {
            enabled: hover.hovered
            ColorAnimation { duration: Style.hoverDuration }
        }
        color: hover.hovered ? Style.hover : UI.Style.surfaceHoverClear
    }

    Rectangle {
        id: glow
        anchors.fill: parent
        anchors.margins: Style.highlightInset
        radius: Style.highlightRadius
        color: Style.startingGlow
        opacity: 0
        visible: !starting.reducedMotion

        SequentialAnimation on opacity {
            running: glow.visible
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: 1; duration: Style.startingCycle / 2; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1; to: 0; duration: Style.startingCycle / 2; easing.type: Easing.InOutSine }
        }
    }

    TaskIcon {
        button: starting
        source: starting.modelData.icon || "application-x-executable"
    }

    TaskbarTip {
        text: starting.modelData.name || ""
    }

    Loader {
        active: starting.tasksRoot.loaded
        sourceComponent: StartingCard {
            button: starting
            tasksRoot: starting.tasksRoot
            desktopId: starting.modelData.desktopId
            appName: starting.modelData.name || ""
            appIcon: starting.modelData.icon || "application-x-executable"
        }
    }

    // Under the icon, or upright on the screen edge side of it on a rail;
    // length is the line's extent either way, which the stretch animates.
    Rectangle {
        id: mark
        property real length: Style.markWidth
        // Placed by x and y, not anchors: anchors switched over while the
        // bar moves between the bottom and a rail can hold on to both sides
        // and stretch the line across the button.
        x: !Style.vertical ? Math.round((parent.width - width) / 2)
            : Style.leftEdge ? Style.markBottom : parent.width - width - Style.markBottom
        y: Style.vertical ? Math.round((parent.height - height) / 2) : parent.height - height - Style.markBottom
        height: Style.vertical ? length : Style.markHeight
        radius: 2
        width: Style.vertical ? Style.markHeight : length
        color: Style.startingMark
    }

    SequentialAnimation {
        running: starting.visible && !starting.reducedMotion
        loops: Animation.Infinite
        ParallelAnimation {
            NumberAnimation { target: mark; property: "length"; from: Style.markWidth; to: Style.startingWidth; duration: Style.startingCycle * 0.6; easing.type: Easing.InOutSine }
            NumberAnimation { target: mark; property: "opacity"; from: 0.5; to: 1; duration: Style.startingCycle * 0.6; easing.type: Easing.InOutSine }
        }
        ParallelAnimation {
            NumberAnimation { target: mark; property: "length"; from: Style.startingWidth; to: Style.markWidth; duration: Style.startingCycle * 0.4; easing.type: Easing.InOutSine }
            NumberAnimation { target: mark; property: "opacity"; from: 1; to: 0.5; duration: Style.startingCycle * 0.4; easing.type: Easing.InOutSine }
        }
    }
}
