pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// Windows mode in Settings' words (Windows apps > Windows mode): whether it
// is set up, then running, paused, saved to disk or off, and which Windows
// apps are open (model .w-win). Not offered at all where Windows mode isn't
// installed. A click opens its Settings page.
EdgeWidget {
    id: widget

    title: qsTr("Windows mode")
    iconName: "windowsapps"
    available: winmode.installed
    stripWidth: 200
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    WindowsModeState {
        id: winmode
    }

    readonly property var info: winmode.status
    // Not "state": Item has one.
    readonly property string phase: winmode.state
    readonly property string vm: winmode.vm
    readonly property var apps: winmode.openApps

    // The model's big word is On or Off, with what that means beside it and
    // a line under it. Every other state says itself the same way, in a
    // short word that fits the card and the strip.
    readonly property string big: phase === "setup" ? qsTr("%1%").arg(info.percent || 0)
        : phase === "ready" && vm === "running" ? qsTr("On") : qsTr("Off")

    readonly property string detail: {
        if (phase === "setup") {
            return qsTr("Setting up");
        }
        if (phase === "failed") {
            return qsTr("Setup didn't finish");
        }
        if (phase !== "ready") {
            return qsTr("Not set up");
        }
        if (vm === "running") {
            return apps.length === 0 ? qsTr("No apps open")
                : apps.length === 1 ? qsTr("1 app open") : qsTr("%1 apps open").arg(apps.length);
        }
        return vm === "paused" ? qsTr("Paused") : vm === "saved" ? qsTr("Saved") : qsTr("Shut down");
    }

    // The memory Windows holds when Settings has the figure, else which apps
    // are open, else how soon it opens.
    readonly property string third: {
        if (phase === "setup") {
            return "";
        }
        if (phase !== "ready") {
            return qsTr("Set it up in Settings");
        }
        // Running, what Windows itself uses; paused, what it holds on this PC.
        const used = vm === "running" ? Number(info.memoryUsed) || 0 : 0;
        const held = winmode.size(used || Number(info.memoryHeld) || 0);
        if (held.length > 0) {
            return qsTr("Using %1 of memory").arg(held);
        }
        if (vm === "running") {
            return apps.join(", ");
        }
        return vm === "paused" ? qsTr("Opens in about 1 second")
            : vm === "saved" ? qsTr("Opens in about 5 seconds") : qsTr("Opens in about 30 seconds");
    }

    MouseArea {
        x: -widget.leftPadding
        y: -widget.topPadding
        width: widget.width
        height: widget.height
        enabled: !widget.editing
        cursorShape: Qt.PointingHandCursor
        onClicked: AppsLauncher.openSettings("windowsmode")
    }

    Column {
        id: column
        width: parent.width
        spacing: widget.spacing

        EdgeHeading {
            width: parent.width
            text: widget.title
            iconName: widget.iconName
        }

        Row {
            width: parent.width
            spacing: 10

            UI.Label {
                id: bigLabel
                size: widget.strip ? 23 : 27
                font.weight: UI.Style.weightLight
                lineHeight: 1.08
                width: Math.min(implicitWidth, parent.width * 0.6)
                text: widget.big
            }
            UI.Label {
                anchors.baseline: bigLabel.baseline
                width: parent.width - bigLabel.width - parent.spacing
                size: 12
                color: UI.Style.inkMuted
                text: widget.detail
            }
        }

        UI.Label {
            width: parent.width
            visible: text.length > 0
            size: 12
            color: UI.Style.inkMuted
            text: widget.third
        }
    }
}
