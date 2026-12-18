import QtQuick
import QtQuick.Templates as T
import WildOS.UI as UI

// A navigation entry: 38px, line icon and label. The current one gets the
// selected fill, the accent pill that travels to it from the last one and
// an accent icon, as in the design; its label keeps its weight, as
// Windows' does, so it never shifts. The sidebar items take the token
// radius 8.
T.AbstractButton {
    id: item

    property string iconName
    property bool current: false
    // A small accent dot after the label, for something new on the page
    // (What's new after an update).
    property bool badge: false

    implicitHeight: Math.max(38, label.implicitHeight + 16)
    width: parent ? parent.width : implicitWidth
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.PageTab
    Accessible.name: text
    Accessible.description: badge ? qsTr("Something new to see") : ""
    Accessible.selected: current

    background: Rectangle {
        radius: UI.Style.radiusSm
        Behavior on color {
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: item.down ? UI.Style.surfaceControlPressed : item.hovered ? UI.Style.surfaceHover : item.current ? UI.Style.surfaceSelected : UI.Style.surfaceHoverClear

        UI.SelectionPill {
            x: 0
            anchors.verticalCenter: parent.verticalCenter
            current: item.current
            length: 16
        }

        UI.FocusRing {
            visible: item.visualFocus
            anchors.margins: -2
            targetRadius: UI.Style.radiusSm
        }
    }

    contentItem: Item {
        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: 12
            spacing: 12

            UI.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: item.iconName
                size: 17
                strokeWidth: item.current ? 1.9 : 1.8
                color: item.current ? UI.Style.accent : UI.Style.iconInk
            }

            UI.Label {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                text: item.text
                color: item.down ? UI.Style.inkPressed : UI.Style.ink
            }

            Rectangle {
                visible: item.badge
                anchors.verticalCenter: parent.verticalCenter
                width: 7
                height: 7
                radius: 3.5
                color: UI.Style.accent
            }
        }
    }
}
