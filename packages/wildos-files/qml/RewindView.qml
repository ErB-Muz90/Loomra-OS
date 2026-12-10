pragma ComponentBehavior: Bound

import QtQuick
import WildOS.Files
import WildOS.UI as UI

// The folder as it was at the point picked on Rewind's timeline: a plain
// list, read-only. Items changed since are tagged "Different from now",
// and items gone since are listed, tagged "Deleted since".
FocusScope {
    id: list

    required property var timeline
    property int current: -1
    signal openRow(int row)

    Connections {
        target: list.timeline
        function onEntriesChanged() {
            list.current = -1;
        }
    }

    ListView {
        id: rows
        anchors.fill: parent
        anchors.topMargin: 6
        clip: true
        model: list.timeline.entries
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: list.current
        keyNavigationEnabled: true
        focus: true
        activeFocusOnTab: true
        Keys.onUpPressed: list.current = Math.max(0, list.current - 1)
        Keys.onDownPressed: list.current = Math.min(count - 1, list.current + 1)
        Keys.onReturnPressed: if (list.current >= 0) list.openRow(list.current)
        UI.ScrollBar.vertical: UI.ScrollBar {}

        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool selected: list.current === index
            width: rows.width
            height: Metrics.rowHeight

            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                radius: 6
                color: row.selected ? UI.Style.accentSelected : hover.hovered ? UI.Style.surfaceHover : "transparent"
            }

            HoverHandler {
                id: hover
            }

            TapHandler {
                onTapped: {
                    list.current = row.index;
                    rows.forceActiveFocus();
                }
                onDoubleTapped: list.openRow(row.index)
            }

            FileIcon {
                id: icon
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                iconName: row.modelData.icon
                size: 20
                faded: row.modelData.status === "deleted"
            }

            UI.Label {
                anchors.left: icon.right
                anchors.leftMargin: 10
                anchors.right: tag.visible ? tag.left : dateLabel.left
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.shownName
                elide: Text.ElideMiddle
                color: row.selected ? UI.Style.inkStrong : UI.Style.ink
            }

            UI.Chip {
                id: tag
                anchors.right: dateLabel.left
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                visible: row.modelData.status !== "same" && list.timeline.position < list.timeline.moments.length - 1
                text: row.modelData.status === "deleted" ? qsTr("Deleted since") : qsTr("Different from now")
                tone: row.modelData.status === "deleted" ? "warning" : ""
            }

            UI.Label {
                id: dateLabel
                anchors.right: sizeLabel.left
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 150
                text: row.modelData.dateText
                size: 12
                color: UI.Style.inkMuted
                elide: Text.ElideRight
            }

            UI.Label {
                id: sizeLabel
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                width: 70
                horizontalAlignment: Text.AlignRight
                text: row.modelData.sizeText
                size: 12
                color: UI.Style.inkMuted
            }
        }
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 380)
        spacing: 10
        visible: rows.count === 0

        UI.Spinner {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: list.timeline.listing
        }

        UI.Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: !list.timeline.listing
            text: list.timeline.problem.length > 0 ? list.timeline.problem : qsTr("This folder was empty then.")
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
        }
    }
}
