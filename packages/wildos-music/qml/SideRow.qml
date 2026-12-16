import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// A row in the sidebar (AppMusic.dc): 34px, 8px in from each side, an icon,
// the name and a count. The open one has the neutral selected fill and
// the small accent pill at its left edge, which travels to it from the
// last one; its name keeps its weight, as Windows' does.
Item {
    id: row

    property string iconName
    property string text
    property int count: -1
    property bool current: false
    // Only the icon, with the name as a hover label: the folded column.
    property bool compact: false

    signal clicked()
    signal menuRequested(real x, real y)

    implicitHeight: 34
    activeFocusOnTab: true
    Accessible.role: Accessible.ListItem
    Accessible.name: count >= 0 ? qsTr("%1, %2").arg(text).arg(count) : text
    Accessible.selected: current
    Accessible.onPressAction: row.clicked()
    Keys.onReturnPressed: row.clicked()
    Keys.onEnterPressed: row.clicked()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            row.menuRequested(18, row.height);
            event.accepted = true;
        }
    }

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

        MusicIcon {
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
        UI.Label {
            visible: row.count >= 0 && !row.compact
            text: MusicStyle.count(row.count)
            size: 12
            color: UI.Style.inkSubtle
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function (event) {
            if (event.button === Qt.RightButton) {
                row.menuRequested(event.x, event.y);
            } else {
                row.clicked();
            }
        }
    }

    UI.Tooltip {
        visible: row.compact && mouse.containsMouse
        text: row.text
    }
}
