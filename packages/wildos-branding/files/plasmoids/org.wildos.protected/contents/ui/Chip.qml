import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The taskbar button: a 16 px shield in a 32 px cell with a 30 by 40 hover,
// the same as the tray's icons and the Updates button, so the gaps between
// them all match. No label. The
// shield carries the state: accent with a tick when all is well, sand with
// "!" when something needs doing, and plain while the first check runs (so
// login never flashes a warning) or while updates have not been checked.
MouseArea {
    id: chip

    required property var security

    property bool wasExpanded: false

    // The panel puts 4 px between widgets (Plasma's spacing, which does not
    // grow with the taskbar), where the tray's own icons sit edge to edge.
    // 4 px less than the tray's 32 px cell keeps the icons 32 px apart, the
    // same as Wi-Fi, volume and battery. The hover is 2 px shorter than that
    // along the bar, so two lit at once (one open, the next under the
    // pointer) always keep a gap instead of running into each other.
    // The taskbar's size (Settings > Personalisation > Taskbar): 1 at
    // Standard, and the button, its hover and its icon in proportion.
    readonly property real s: WildOS.TaskbarStyle.scale
    // On a rail at the left or right the 27 px runs down the bar instead
    // and the hover turns on its side, 40 wide by 30 tall.
    readonly property bool vertical: WildOS.TaskbarStyle.vertical
    readonly property int along: Math.round(32 * s) - 4
    readonly property int hover: Math.round(30 * s)
    readonly property int across: Math.round(44 * s)

    visible: !security.hiddenByChoice
    Layout.minimumWidth: !visible ? 0 : vertical ? across : along
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: !visible ? 0 : vertical ? along : across
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Security: %1").arg(security.chipText.toLowerCase())
    Accessible.description: security.toolTipSubText

    // Remembering the state at press time stops a click that closes the popup
    // (it loses focus first) from opening it again straight away.
    onPressed: mouse => {
        if (mouse.button === Qt.LeftButton) {
            wasExpanded = security.expanded;
        }
    }
    onClicked: mouse => {
        if (mouse.button === Qt.RightButton) {
            openMenu(mouse.x, mouse.y);
        } else {
            security.expanded = !wasExpanded;
        }
    }

    // A right click gives the short list Windows gives its corner icons.
    // It opens in a window of its own, above the taskbar, as the taskbar is
    // too short to hold it, or beside a rail at the left or right.
    function openMenu(px: real, py: real): void {
        menu.entries = [
            { text: qsTr("Privacy and security settings"), icon: "menu-settings", run: () => security.openPrivacy() },
            { text: qsTr("Firewall settings"), icon: "firewall", run: () => security.openSettings("firewall") }
        ];
        if (chip.vertical) {
            const at = WildOS.TaskbarStyle.popupPosition(chip, menu.implicitWidth, menu.implicitHeight, px, py);
            menu.x = Math.round(at.x);
            menu.y = Math.round(at.y);
        } else {
            const scene = chip.mapToItem(null, 0, 0);
            menu.x = Math.round(px - menu.implicitWidth / 2);
            menu.y = Math.round(-scene.y - 12 - menu.implicitHeight);
        }
        menu.open();
    }

    UI.Menu {
        id: menu
        popupType: T.Popup.Window
        minimumWidth: 264
    }

    Rectangle {
        anchors.centerIn: parent
        width: chip.vertical ? Math.round(40 * chip.s) : chip.hover
        height: chip.vertical ? chip.hover : Math.round(40 * chip.s)
        radius: 8 * chip.s
        // Fades in on hover and clears at once, so moving along a list
        // never lights two items. It comes before the colour so it sees
        // the change in hover first.
        Behavior on color {
            enabled: chip.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: chip.pressed ? UI.Style.surfacePressed : chip.security.expanded ? UI.Style.surfaceSelected : chip.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    ShieldGlyph {
        anchors.centerIn: parent
        width: Math.round(16 * chip.s)
        height: Math.round(16 * chip.s)
        mark: chip.security.level === "protected" ? "tick"
            : chip.security.level === "attention" ? "bang" : ""
        color: chip.security.level === "attention" ? UI.Style.warning : UI.Style.accent
    }
}
