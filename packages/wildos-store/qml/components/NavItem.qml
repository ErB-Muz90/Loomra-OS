import QtQuick
import QtQuick.Templates as T
import WildOS.UI as UI

// A section in the Store's sidebar: 34px, a 17px line icon, 14px name. The
// current one gets the selected wash, an accent icon and the accent pill,
// which travels to it from the last one; its name keeps its weight, as
// Windows' does. Updates carries a count; Library a small ring while apps
// install.
T.AbstractButton {
    id: item

    property string iconName
    property bool current: false
    property int badge: 0
    property bool working: false
    // The Loomra OS mark in place of a line icon.
    property bool mark: false
    // Only the icon, with the name as a hover label: the folded sidebar. A
    // count or an install in progress shows as a dot on the icon.
    property bool compact: false

    implicitHeight: Math.max(34, Math.ceil(label.implicitHeight) + 14)
    // Read by the window, which widens the sidebar to fit the longest name.
    implicitWidth: 10 + 17 + 11 + Math.ceil(label.implicitWidth) + 10 + (badge > 0 ? badgePill.width + 11 : working ? 29 : 0)
    width: parent ? parent.width : implicitWidth
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    Accessible.role: Accessible.PageTab
    Accessible.name: badge > 0 ? qsTr("%1, %2").arg(text).arg(badge) : working ? qsTr("%1, installing").arg(text) : text
    Accessible.selected: current

    background: Rectangle {
        radius: UI.Style.radiusSm
        color: item.down ? UI.Style.surfaceControlPressed
             : item.current ? Metrics.navSelected
             : item.hovered ? Metrics.rowHover : Qt.alpha(Metrics.rowHover, 0)
        Behavior on color {
            ColorAnimation { duration: UI.Style.hoverDuration }
        }

        UI.SelectionPill {
            anchors.verticalCenter: parent.verticalCenter
            current: item.current
            length: 16
        }

        UI.FocusRing {
            visible: item.visualFocus
            targetRadius: UI.Style.radiusSm
        }
    }

    contentItem: Item {
        StoreIcon {
            id: icon
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: !item.mark
            name: item.iconName
            size: 17
            strokeWidth: 1.8
            color: item.current ? UI.Style.accent : Metrics.inkSecondary
        }

        WildOSMark {
            visible: item.mark
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            size: 17
        }

        UI.Label {
            id: label
            visible: !item.compact
            anchors.left: icon.right
            anchors.leftMargin: 11
            anchors.right: badgePill.visible ? badgePill.left : ring.visible ? ring.left : parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: item.text
            size: 14
            font.weight: UI.Style.weightMedium
            color: item.down ? UI.Style.inkPressed : UI.Style.ink
        }

        Rectangle {
            id: badgePill
            visible: item.badge > 0 && !item.compact
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(20, badgeText.implicitWidth + 12)
            height: 20
            radius: 10
            color: UI.Style.accent

            UI.Label {
                id: badgeText
                anchors.centerIn: parent
                text: item.badge > 99 ? "99+" : item.badge
                size: 11.5
                font.weight: UI.Style.weightBold
                color: UI.Style.textOnAccent
            }
        }

        Ring {
            id: ring
            visible: item.working && item.badge <= 0 && !item.compact
            anchors.right: parent.right
            anchors.rightMargin: 11
            anchors.verticalCenter: parent.verticalCenter
            size: 18
            mode: "spin"
            centre: "stop"
        }

        Rectangle {
            visible: item.compact && (item.badge > 0 || item.working)
            x: 10 + 17 - 5
            y: (parent.height - 17) / 2 - 3
            width: 8
            height: 8
            radius: 4
            color: UI.Style.accent
        }
    }

    UI.Tooltip {
        visible: item.compact && item.hovered
        text: item.text
    }
}
