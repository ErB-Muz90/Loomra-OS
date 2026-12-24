pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// Protection and updates in a glance (model .w-sec): the shield, one word
// for the whole state in the taskbar's Protected chip's words, what is on
// or what needs a look, and where updates stand. Everything comes from
// security-status, which Settings' Privacy and security page and the chip
// read too, so the three never disagree. A click opens Privacy and
// security, or Updates when updates are what needs a look.
EdgeWidget {
    id: widget

    title: qsTr("Security and updates")
    iconName: "shield-check"
    available: security.available
    stripWidth: 220
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property date now: new Date()

    SecurityState {
        id: security
        active: widget.visible
        onStatusChanged: widget.now = new Date()
    }

    readonly property var s: security.status
    readonly property var warnings: security.warnings
    readonly property bool unchecked: security.checked && s.updates === "unknown"

    function number(value: var): int {
        const n = parseInt(value, 10);
        return isNaN(n) ? 0 : n;
    }

    function plural(n: int, one: string, many: string): string {
        return n === 1 ? one : many.arg(n);
    }

    // The chip's words (org.wildos.protected chipText).
    readonly property string headline: !security.checked ? qsTr("Checking")
        : warnings.length > 0 ? qsTr("Action needed")
        : unchecked ? qsTr("Check updates") : qsTr("Protected")

    // The chip's words for each warning, first one first.
    function warningText(key: string): string {
        switch (key) {
        case "firewall":
            return qsTr("Firewall is off");
        case "encryption":
            return qsTr("This disk isn't encrypted");
        case "updates":
            return plural(number(s.updates_security), qsTr("1 security update is ready"), qsTr("%1 security updates are ready"));
        case "apps":
            return qsTr("Apps aren't being contained");
        case "devices":
            return qsTr("New USB devices aren't checked");
        case "secureboot":
            return qsTr("Secure Boot is off");
        }
        return "";
    }

    readonly property string protections: {
        if (!security.checked) {
            return qsTr("Looking at this PC");
        }
        if (warnings.length > 0) {
            const first = warningText(warnings[0]);
            return warnings.length === 1 ? first : qsTr("%1, and %2 more").arg(first).arg(warnings.length - 1);
        }
        const firewall = s.firewall === "on";
        const encryption = s.encryption === "on";
        return firewall && encryption ? qsTr("Firewall and encryption on")
            : firewall ? qsTr("Firewall on")
            : encryption ? qsTr("Encryption on") : qsTr("Nothing needs a look");
    }

    function ago(epoch: int): string {
        const minutes = Math.floor((now.getTime() / 1000 - epoch) / 60);
        if (minutes < 1) {
            return qsTr("just now");
        }
        if (minutes < 60) {
            return plural(minutes, qsTr("1 minute ago"), qsTr("%1 minutes ago"));
        }
        const hours = Math.floor(minutes / 60);
        if (hours < 24) {
            return plural(hours, qsTr("1 hour ago"), qsTr("%1 hours ago"));
        }
        const days = Math.floor(hours / 24);
        return days === 1 ? qsTr("yesterday") : qsTr("%1 days ago").arg(days);
    }

    readonly property string updatesLine: {
        if (!security.checked) {
            return "";
        }
        const others = number(s.updates_other);
        const checkedAt = number(s.updates_checked);
        if (s.updates === "na") {
            return qsTr("Updates start once Loomra OS is installed");
        }
        if (s.updates === "unknown") {
            return checkedAt > 0 ? qsTr("Updates not checked since %1").arg(ago(checkedAt)) : qsTr("Updates not checked yet");
        }
        if (s.updates === "waiting") {
            return others > 0 ? plural(others, qsTr("1 other update waiting"), qsTr("%1 other updates waiting")) : qsTr("Install them from Updates");
        }
        if (others > 0) {
            return plural(others, qsTr("1 update waiting"), qsTr("%1 updates waiting"));
        }
        return checkedAt > 0 ? qsTr("Up to date, checked %1").arg(ago(checkedAt)) : qsTr("Up to date");
    }

    // "checked 5 minutes ago" moves on with the clock while shown.
    Timer {
        running: widget.visible && security.checked
        repeat: true
        interval: 60000
        onTriggered: widget.now = new Date()
    }

    MouseArea {
        x: -widget.leftPadding
        y: -widget.topPadding
        width: widget.width
        height: widget.height
        enabled: !widget.editing
        cursorShape: Qt.PointingHandCursor
        onClicked: AppsLauncher.openSettings(widget.warnings[0] === "updates" || widget.unchecked ? "update"
            : widget.warnings[0] === "firewall" ? "firewall" : "privacy")
    }

    Column {
        id: column
        y: widget.strip ? Math.round((parent.height - implicitHeight) / 2) : 0
        width: parent.width
        spacing: 6

        Row {
            width: parent.width
            spacing: 10

            Rectangle {
                id: shield
                readonly property color tone: widget.warnings.length > 0 ? UI.Style.warning : UI.Style.accent
                anchors.verticalCenter: parent.verticalCenter
                width: 34
                height: 34
                radius: 17
                color: Qt.alpha(tone, 0.22)

                UI.Icon {
                    anchors.centerIn: parent
                    name: widget.warnings.length > 0 ? "shield-alert" : "shield-check"
                    size: 18
                    color: shield.tone
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - shield.width - parent.spacing
                spacing: 1

                UI.Label {
                    width: parent.width
                    size: 14
                    font.weight: UI.Style.weightMedium
                    color: widget.warnings.length > 0 ? UI.Style.warning : UI.Style.ink
                    text: widget.headline
                }
                UI.Label {
                    width: parent.width
                    size: 12
                    color: UI.Style.inkMuted
                    text: widget.protections
                }
            }
        }

        UI.Label {
            width: parent.width
            visible: text.length > 0
            size: 12
            color: UI.Style.inkMuted
            text: widget.updatesLine
        }
    }
}
