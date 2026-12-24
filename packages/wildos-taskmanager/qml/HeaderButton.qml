import QtQuick
import WildOS.UI as UI

// The page header's buttons (TaskManager.dc "Run new task", "End task"):
// the small Loomra OS button with a 16px icon and 12px padding. In a narrow
// window only the icon shows, with the name as a hover label, as Windows'
// Task Manager does.
UI.Button {
    id: button

    property bool iconOnly: false

    size: "small"
    leftPadding: iconOnly ? 9 : 12
    rightPadding: leftPadding
    implicitWidth: iconOnly ? 34 : Math.max(64, implicitContentWidth + leftPadding + rightPadding)
    iconSize: 16
    iconStroke: primary ? 2.2 : 1.8

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8

            UI.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: button.iconName
                size: button.iconSize
                strokeWidth: button.iconStroke
                color: button.iconColor
            }

            UI.Label {
                visible: !button.iconOnly
                anchors.verticalCenter: parent.verticalCenter
                text: button.text
                size: button.fontSize
                font.weight: button.primary ? UI.Style.weightSemiBold : UI.Style.weightMedium
                color: button.textColor
            }
        }
    }

    UI.Tooltip {
        visible: button.iconOnly && button.hovered
        text: button.text
    }
}
