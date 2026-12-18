pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.wildos.shell as WildOS

// What sits on the taskbar: the arrow (only when something is behind it),
// the inline app icons, the "safely remove" icon while a drive is in use,
// and a cup while a hot corner keeps the computer awake.
Item {
    id: slot

    required property var tray

    // Every icon is 16 px in a 32 px button, which leaves 16 px between two
    // of them, the same as between Wi-Fi and volume. Left alone, the row put
    // its first icon 9 px from the divider, so the row starts a little
    // further in and that gap comes out at 16 px too. The arrow is narrower
    // than an icon and needs less of a start. The row ends where its last
    // button does: tucked in under Quick settings' padding, that button's
    // hover covered the pill's rounded end whenever both were lit.
    // All of it scales with the taskbar's size, 1 at Standard.
    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property int cell: Math.round(32 * s)
    // The hover is 2 px shorter than the cell along the bar, so the arrow
    // lit while its popup is open and the icon next to it under the
    // pointer keep a gap between them instead of touching.
    readonly property int hover: Math.round(30 * s)
    readonly property int lead: Math.round((tray.overflowCount > 0 ? 4 : 7) * s)
    // On a rail down the left or right edge the icons stack in a column.
    // The lead above is for neighbours to the side, so here
    // every icon is simply the design's gap from the next, and half a gap
    // is kept at each end so the widgets above and below sit as far off.
    readonly property bool vertical: WildOS.TaskbarStyle.vertical
    readonly property int gap: Math.round(0.26 * WildOS.TaskbarStyle.height)

    Layout.minimumWidth: vertical ? 0 : Math.max(0, row.implicitWidth + lead)
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: vertical ? row.implicitHeight + gap : Math.round(44 * s)
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY

    // A grid of one row, or of one column on a rail. Left to right with no
    // column limit it lays out exactly as a row does.
    GridLayout {
        id: row

        readonly property var tray: slot.tray

        x: slot.vertical ? 0 : slot.lead
        y: slot.vertical ? Math.round(slot.gap / 2) : 0
        width: slot.vertical ? parent.width : implicitWidth
        height: slot.vertical ? implicitHeight : parent.height
        flow: slot.vertical ? GridLayout.TopToBottom : GridLayout.LeftToRight
        columnSpacing: 0
        rowSpacing: slot.vertical ? slot.gap : 0

        HoverHandler {
            onPointChanged: Nav.keyboard = false
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                Nav.keyboard = true;
            }
            event.accepted = false;
        }

        TrayButton {
            visible: row.tray.overflowCount > 0
            Layout.preferredWidth: slot.vertical ? -1 : slot.cell
            Layout.preferredHeight: slot.vertical ? slot.cell : -1
            Layout.fillWidth: slot.vertical
            Layout.fillHeight: !slot.vertical
            checked: row.tray.expanded && row.tray.mode === "overflow"
            tip: qsTr("Show hidden icons")
            // It points the way the hidden icons open: up off a bar along
            // the bottom, out from the screen edge off a rail.
            iconName: !slot.vertical ? "chevron-up" : WildOS.TaskbarStyle.edge === "left" ? "chevron-right" : "chevron-left"
            onActivated: row.tray.open("overflow")
        }

        Repeater {
            model: row.tray.items

            TrayIcon {
                required property int index
                visible: row.tray.inlineRows.indexOf(index) >= 0
                Layout.preferredWidth: slot.vertical ? -1 : slot.cell
                Layout.preferredHeight: slot.vertical ? slot.cell : -1
                // The panel gives this row less height than the 44 px the other
                // taskbar buttons ask for, and a taller item would hang from the
                // row's top edge, a few pixels below the shield and Wi-Fi icons.
                // Filling the row keeps every icon on the taskbar's centre line,
                // and filling the column on a rail keeps it on the rail's.
                Layout.fillWidth: slot.vertical
                Layout.fillHeight: !slot.vertical
                fillWidth: slot.vertical ? Math.round(40 * slot.s) : slot.hover
                fillHeight: slot.vertical ? slot.hover : Math.round(40 * slot.s)
                iconSize: Math.round(16 * slot.s)
            }
        }

        // A USB plug with a tick, Windows' "safely remove hardware" mark,
        // which the shared icon set does not have.
        TrayButton {
            visible: row.tray.mountedDrives.count > 0
            Layout.preferredWidth: slot.vertical ? -1 : slot.cell
            Layout.preferredHeight: slot.vertical ? slot.cell : -1
            Layout.fillWidth: slot.vertical
            Layout.fillHeight: !slot.vertical
            checked: row.tray.expanded && row.tray.mode === "usb"
            tip: qsTr("Safely remove a drive")
            glyph: "M8 3h6v6H8zM6 9h10v6a3 3 0 0 1-3 3h-4a3 3 0 0 1-3-3zM11 18v3M14 13.5l2 2 4-4"
            onActivated: row.tray.open("usb")
        }

        // The cup quick settings uses for its own Keep awake.
        TrayButton {
            visible: WildOS.KeepAwake.active
            Layout.preferredWidth: slot.vertical ? -1 : slot.cell
            Layout.preferredHeight: slot.vertical ? slot.cell : -1
            Layout.fillWidth: slot.vertical
            Layout.fillHeight: !slot.vertical
            tip: qsTr("Keep awake is on. Click to turn it off")
            accessibleName: qsTr("Turn off keep awake")
            glyph: "M5 9.5h11V14a5 5 0 0 1-5 5h-1a5 5 0 0 1-5-5V9.5zM16 11h1.5a2.5 2.5 0 0 1 0 5H16M8 3.5v3M10.5 3.5v3M13 3.5v3"
            onActivated: WildOS.KeepAwake.turnOff()
        }
    }
}
