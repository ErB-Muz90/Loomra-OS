import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// A row in the side column (AppBackup.dc): 34px, 8px in from each side, a
// 16px icon and the page's name. The open one has the neutral selected
// fill and the accent pill at its left edge, which travels to it from the
// last one; its name keeps its weight, as Windows' does.
Item {
    id: row

    property string iconName
    property string text
    property bool current: false
    // Only the icon, with the name as a hover label: the folded column.
    property bool compact: false

    signal clicked()

    implicitHeight: 34
    activeFocusOnTab: true
    Accessible.role: Accessible.PageTab
    Accessible.name: text
    Accessible.selected: current
    Keys.onReturnPressed: row.clicked()
    Keys.onSpacePressed: row.clicked()

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        radius: UI.Style.radiusXs
        Behavior on color {
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: mouse.pressed ? UI.Style.surfaceControlPressed : row.current ? UI.Style.surfaceSelected : mouse.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear

        UI.SelectionPill {
            x: 0
            anchors.verticalCenter: parent.verticalCenter
            current: row.current
            length: parent.height - 18
        }

        UI.FocusRing {
            visible: row.activeFocus
            targetRadius: UI.Style.radiusXs
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 18
        anchors.rightMargin: 18
        spacing: 11

        BackupIcon {
            name: row.iconName
            size: 16
            color: row.current ? UI.Style.iconInk : UI.Style.inkMuted
        }
        UI.Label {
            visible: !row.compact
            Layout.fillWidth: true
            text: row.text
            size: 13
            color: mouse.pressed ? UI.Style.inkPressed : UI.Style.ink
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.clicked()
    }

    UI.Tooltip {
        visible: row.compact && mouse.containsMouse
        text: row.text
    }
}
