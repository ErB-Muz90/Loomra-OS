pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// "Arrange this whole desktop" under the snap layouts (ArrangeWindows.dc,
// board 3): the six layouts as 52 px tiles three across, the picture alone
// with its name in the panel's hint line while the pointer is on it. The
// desktop's layout, if it is arranged, keeps the hover fill with its main
// window in the accent. Loaded by its file name from SnapPanel, so a KWin
// still running from before the update (without LayoutPicture) keeps its
// snap layouts.
ColumnLayout {
    id: row

    // The layout the desktop is arranged in, or "Off".
    property string current: "Off"
    // Lit by a drag that holds the pointer, which hit-tests instead.
    property string active: ""
    property bool interactive: true
    // The tile the pointer is on, for the hint line.
    readonly property string hovered: hoveredKind
    property string hoveredKind: ""

    signal chosen(string kind)

    // The scrolling strip takes the whole last row (see LayoutChooser).
    readonly property var kinds: ["MasterStack", "Columns", "CenterTile", "Stacked", "Monocle", "AutoGrid", "Emerge"]
    readonly property var titles: ({
        "MasterStack": qsTr("Main and side"),
        "Columns": qsTr("Columns"),
        "CenterTile": qsTr("Centre focus"),
        "Stacked": qsTr("Stacked"),
        "Monocle": qsTr("One at a time"),
        "AutoGrid": qsTr("Grid"),
        "Emerge": qsTr("Scrolling strip")
    })

    spacing: 10

    // The tile under a point in the row's own coordinates, or "".
    function kindAt(x: real, y: real): string {
        for (let i = 0; i < tiles.count; ++i) {
            const tile = tiles.itemAt(i);
            const p = tile.mapFromItem(row, x, y);
            if (p.x >= 0 && p.y >= 0 && p.x < tile.width && p.y < tile.height) {
                return tile.modelData;
            }
        }
        return "";
    }

    UI.Label {
        Layout.fillWidth: true
        Layout.topMargin: 4
        text: qsTr("Arrange this whole desktop")
        size: 12
        font.weight: UI.Style.weightSemiBold
        color: UI.Style.inkStatus
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: 8
        rowSpacing: 8

        Repeater {
            id: tiles
            model: row.kinds

            Rectangle {
                id: tile
                required property string modelData
                readonly property bool lit: row.current === modelData || row.active === modelData || hover.hovered
                readonly property bool wide: modelData === "Emerge"

                Layout.fillWidth: true
                Layout.preferredWidth: wide ? 3 : 1
                Layout.columnSpan: wide ? 3 : 1
                implicitHeight: 52
                radius: 8
                color: lit ? UI.Style.surfaceHover : UI.Style.surfaceRaised
                Accessible.role: Accessible.Button
                Accessible.name: row.titles[modelData]

                HoverHandler {
                    id: hover
                    enabled: row.interactive
                    onHoveredChanged: {
                        if (hovered) {
                            row.hoveredKind = tile.modelData;
                        } else if (row.hoveredKind === tile.modelData) {
                            row.hoveredKind = "";
                        }
                    }
                }

                TapHandler {
                    enabled: row.interactive
                    onTapped: row.chosen(tile.modelData)
                }

                UI.LayoutPicture {
                    anchors.centerIn: parent
                    width: tile.wide ? 2 * 64 + 8 : 64
                    height: 36
                    kind: tile.modelData
                    highlighted: row.current === tile.modelData || row.active === tile.modelData
                }
            }
        }
    }
}
