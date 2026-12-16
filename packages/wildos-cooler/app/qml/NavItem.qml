import QtQuick
import QtQuick.Templates as T
import WildOS.Cooler
import WildOS.UI as UI

// A page in Cooler's list (10.9): 34px, radius 6, 8px in from the column's
// edges, a 16px line icon and the name in 13px. The current page sits on
// the selected fill with the accent pill at its left, which travels to it
// from the last one; its name keeps its weight, as Windows' does. With no
// cooler (10.13) every page is there but faded and cannot be opened.
T.AbstractButton {
    id: item

    property string iconName
    property bool current: false

    x: 8
    width: parent ? parent.width - 16 : implicitWidth
    implicitHeight: Math.max(34, label.implicitHeight + 14)
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.PageTab
    Accessible.name: text
    Accessible.selected: current

    background: Rectangle {
        radius: UI.Style.radiusXs
        Behavior on color {
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: item.down ? UI.Style.surfaceControlPressed : item.current ? UI.Style.surfaceSelected : item.hovered ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear

        UI.SelectionPill {
            anchors.verticalCenter: parent.verticalCenter
            current: item.current
            length: parent.height - 18
        }

        UI.FocusRing {
            visible: item.visualFocus
            targetRadius: UI.Style.radiusXs
        }
    }

    contentItem: Item {
        CoolerIcon {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            name: item.iconName
            size: 16
            strokeWidth: 2
            color: item.current ? UI.Style.ink : UI.Style.inkMuted
        }

        Words {
            id: label
            x: 37
            width: parent.width - x - 10
            anchors.verticalCenter: parent.verticalCenter
            text: item.text
            color: item.down ? UI.Style.inkPressed : UI.Style.ink
            opacity: item.enabled ? 1 : 0.45
        }
    }
}
