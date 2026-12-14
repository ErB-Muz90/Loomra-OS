import QtQuick

// A small drawing of one of the layouts arranged windows can take
// (Settings > Multitasking > Arrange windows), shared by Settings, the
// taskbar's arrange flyout, Quick Settings, the layout message and the snap
// layouts flyout so the feature reads as one thing. Windows are placed as
// wildos-shell's wildos_tiling KWin plugin places them, the first (main)
// window drawn solid. "Off" is two loose windows, for arranging by hand.
// From ArrangeWindows.dc.
Item {
    id: picture

    // MasterStack, Columns, CenterTile, Stacked, Monocle, AutoGrid, Emerge
    // or Off.
    property string kind: "MasterStack"
    // The main window in the accent.
    property bool highlighted: false
    // Drawn on an accent fill (a chosen tile): ink is textOnAccent.
    property bool onAccent: false

    implicitWidth: 84
    implicitHeight: 48

    readonly property var cells: ({
        "MasterStack": [[0, 0, 0.5, 1], [0.5, 0, 0.5, 0.5], [0.5, 0.5, 0.5, 0.5]],
        "Columns": [[0, 0, 1 / 3, 1], [1 / 3, 0, 1 / 3, 1], [2 / 3, 0, 1 / 3, 1]],
        "CenterTile": [[0.2, 0, 0.6, 1], [0.8, 0, 0.2, 1], [0, 0, 0.2, 1]],
        "Stacked": [[0, 0, 1, 1 / 3], [0, 1 / 3, 1, 1 / 3], [0, 2 / 3, 1, 1 / 3]],
        "Monocle": [[0.12, 0.12, 0.88, 0.88], [0.06, 0.06, 0.88, 0.88], [0, 0, 0.88, 0.88]],
        "AutoGrid": [[0, 0, 0.5, 0.5], [0.5, 0, 0.5, 0.5], [0.5, 0.5, 0.5, 0.5], [0, 0.5, 0.5, 0.5]],
        // The window in use in view, with its neighbours running off both
        // edges, as the strip does.
        "Emerge": [[0.3, 0, 0.4, 1], [0.72, 0, 0.4, 1], [-0.12, 0, 0.4, 1]],
        "Off": [[0.34, 0.3, 0.6, 0.62], [0.06, 0.08, 0.56, 0.6]]
    })
    readonly property var windows: cells[kind] || cells.Off
    readonly property bool small: width < 70
    readonly property real gap: small ? 1 : 1.5

    function onAccentTone(alpha: real): color {
        return Qt.rgba(Style.textOnAccent.r, Style.textOnAccent.g, Style.textOnAccent.b, alpha);
    }

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: picture.onAccent ? picture.onAccentTone(0.10) : Style.tone(0.04)
        border.width: 1
        border.color: picture.onAccent ? picture.onAccentTone(0.16) : Style.borderGlass
    }

    Item {
        id: room
        anchors.fill: parent
        anchors.margins: picture.small ? 3 : 4
        clip: true

        Repeater {
            // Last to first, so the main window is drawn on top, as the
            // window in use is in One at a time.
            model: picture.windows.slice().reverse()

            Rectangle {
                required property var modelData
                required property int index
                readonly property bool main: index === picture.windows.length - 1
                x: modelData[0] * room.width + picture.gap
                y: modelData[1] * room.height + picture.gap
                width: modelData[2] * room.width - 2 * picture.gap
                height: modelData[3] * room.height - 2 * picture.gap
                radius: 3
                color: main ? (picture.onAccent ? Style.textOnAccent : picture.highlighted ? Style.accent : Style.inkMuted)
                    : picture.onAccent ? picture.onAccentTone(0.16) : Style.tone(0.12)
                opacity: main ? 0.85 : 1
                border.width: main || picture.onAccent ? 0 : 1
                border.color: Style.borderGlass
            }
        }
    }
}
