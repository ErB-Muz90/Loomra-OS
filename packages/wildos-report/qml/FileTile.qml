import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// A file in Downloads, big enough to grab, that drags out of the window as
// the file itself: dropped on GitHub's description or comment box in the
// browser, it attaches there as if it came from Files.
Rectangle {
    id: tile

    property url url
    property string name
    property string iconName: "zip"
    property string hint
    property bool dropped: false

    readonly property bool lit: hover.hovered || drag.active

    Layout.fillWidth: true
    implicitHeight: 64
    radius: UI.Style.radiusPanel
    color: lit ? UI.Style.accentChip : UI.Style.accentTint
    border.width: 1
    border.color: lit ? UI.Style.accentBorderStrong : UI.Style.accentBorder

    // Taken before the press, so the drag carries a picture of the tile
    // from its first move.
    function snapshot() {
        tile.grabToImage(result => tile.Drag.imageSource = result.url);
    }

    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.CopyAction
    Drag.proposedAction: Qt.CopyAction
    Drag.mimeData: ({ "text/uri-list": tile.url.toString() })
    Drag.active: drag.active
    Drag.hotSpot.x: 32
    Drag.hotSpot.y: height / 2
    Drag.onDragFinished: action => {
        if (action === Qt.CopyAction || action === Qt.MoveAction) {
            tile.dropped = true;
        }
    }

    HoverHandler {
        id: hover
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onHoveredChanged: if (hovered) tile.snapshot()
    }
    DragHandler {
        id: drag
        target: null
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 12

        Rectangle {
            implicitWidth: 38
            implicitHeight: 38
            radius: UI.Style.radiusSm
            color: UI.Style.accentAlpha(0.18, 0.13)

            ReportIcon {
                anchors.centerIn: parent
                name: tile.iconName
                size: 20
                color: UI.Style.accentText
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            UI.Label {
                Layout.fillWidth: true
                text: tile.name
                font.weight: UI.Style.weightSemiBold
                elide: Text.ElideMiddle
            }
            UI.Label {
                Layout.fillWidth: true
                text: tile.dropped ? qsTr("Dropped. Wait for GitHub to finish uploading it.") : tile.hint
                size: 12
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
        ReportIcon {
            name: tile.dropped ? "tick" : "more-vertical"
            size: 16
            color: tile.dropped ? UI.Style.accentText : UI.Style.inkSubtle
        }
    }
}
