import QtQuick
import WildOS.UI as UI

// A small drawing of one of the layouts windows can be arranged in, with
// three windows (four for the grid) placed the way the wildos_tiling KWin
// plugin places them, the first window in the accent.
Item {
    id: picture

    property string kind: "MasterStack"
    property bool highlighted: false

    implicitWidth: 112
    implicitHeight: 64

    readonly property var cells: ({
        "MasterStack": [[0, 0, 0.5, 1], [0.5, 0, 0.5, 0.5], [0.5, 0.5, 0.5, 0.5]],
        "Columns": [[0, 0, 1 / 3, 1], [1 / 3, 0, 1 / 3, 1], [2 / 3, 0, 1 / 3, 1]],
        "CenterTile": [[0.2, 0, 0.6, 1], [0.8, 0, 0.2, 1], [0, 0, 0.2, 1]],
        "Stacked": [[0, 0, 1, 1 / 3], [0, 1 / 3, 1, 1 / 3], [0, 2 / 3, 1, 1 / 3]],
        "Monocle": [[0.12, 0.12, 0.88, 0.88], [0.06, 0.06, 0.88, 0.88], [0, 0, 0.88, 0.88]],
        "AutoGrid": [[0, 0, 0.5, 0.5], [0.5, 0, 0.5, 0.5], [0.5, 0.5, 0.5, 0.5], [0, 0.5, 0.5, 0.5]]
    })

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: UI.Style.surfaceRest
        border.width: 1
        border.color: UI.Style.borderGlass
    }

    Item {
        id: room
        anchors.fill: parent
        anchors.margins: 4

        Repeater {
            // Drawn last to first so the first window sits on top, as the
            // window in use does in One at a time.
            model: (picture.cells[picture.kind] || []).slice().reverse()

            Rectangle {
                required property var modelData
                required property int index
                readonly property bool first: index === (picture.cells[picture.kind] || []).length - 1
                x: modelData[0] * room.width + 1.5
                y: modelData[1] * room.height + 1.5
                width: modelData[2] * room.width - 3
                height: modelData[3] * room.height - 3
                radius: 3
                color: first ? (picture.highlighted ? UI.Style.accent : UI.Style.inkMuted) : UI.Style.surfacePressed
                opacity: first ? 0.85 : 1
                border.width: 1
                border.color: UI.Style.borderGlass
            }
        }
    }
}
