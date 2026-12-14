import QtQuick
import WildOS.UI as UI

// The snap layouts popover of Snap.dc: 300px wide, 14px padding, the menu
// glass at radius 14 with its edge and shadow, "Snap this window" over the
// layouts and a muted hint under them. Shared by the hover and drag flyout
// and the Meta+Z overlay, which only change the hint.
UI.Glass {
    id: panel

    property alias grid: grid
    property string hint: ""
    // Arranged windows: the row of layouts under the snap layouts, for the
    // hover and drag pickers. arrangeLayout is the desktop's layout or
    // "Off"; the row is left out while the plugin is not running.
    property bool showArrange: false
    property string arrangeLayout: "Off"
    property string arrangeActive: ""
    property bool arrangeInteractive: true
    readonly property var arrangeRow: arrangeLoader.item

    signal arrangeChosen(string kind)

    level: "menu"
    width: 300
    height: column.implicitHeight + 28

    // Swallows presses on the panel's own padding so they do not close it.
    MouseArea {
        anchors.fill: parent
    }

    Column {
        id: column
        x: 14
        y: 14
        width: parent.width - 28
        spacing: 10

        UI.Label {
            width: parent.width
            text: qsTr("Snap this window")
            size: 12
            font.weight: UI.Style.weightSemiBold
            color: UI.Style.inkStatus
        }

        LayoutGrid {
            id: grid
            width: implicitWidth
            height: implicitHeight
        }

        Loader {
            id: arrangeLoader
            active: panel.showArrange
            visible: status === Loader.Ready
            width: parent.width
            height: item ? item.implicitHeight : 0
            source: "ArrangeRow.qml"

            Binding {
                target: arrangeLoader.item
                property: "current"
                value: panel.arrangeLayout
                when: arrangeLoader.item !== null
            }
            Binding {
                target: arrangeLoader.item
                property: "active"
                value: panel.arrangeActive
                when: arrangeLoader.item !== null
            }
            Binding {
                target: arrangeLoader.item
                property: "interactive"
                value: panel.arrangeInteractive
                when: arrangeLoader.item !== null
            }
            Connections {
                target: arrangeLoader.item
                function onChosen(kind: string): void {
                    panel.arrangeChosen(kind);
                }
            }
        }

        // The arrange tile's name while the pointer (or a drag) is on it.
        UI.Label {
            readonly property string arrangeName: {
                const row = arrangeLoader.item;
                if (!row) {
                    return "";
                }
                const kind = row.hovered || panel.arrangeActive;
                return kind.length > 0 ? row.titles[kind] : "";
            }
            visible: text.length > 0
            width: parent.width
            text: arrangeName.length > 0 ? arrangeName : panel.hint
            size: 12
            wrapMode: Text.Wrap
            color: UI.Style.inkMuted
        }
    }
}
