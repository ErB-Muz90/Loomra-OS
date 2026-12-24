import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The taskbar button, there unless hidden in Settings, drawn as the Updates page draws its
// banner: the Orbit ring while checking, downloading or installing (still
// while the install waits its turn), the closed ring and tick when Loomra OS
// is up to date, and the two-arrow refresh icon while updates wait or the
// last check failed, in white, a little smaller than the shield beside it because it
// fills more of its square, so the two look the same size. A 32 px cell with a 30 by 40 hover, the same as
// the tray's icons and the shield, and as tall as every other taskbar
// button's.
MouseArea {
    id: button

    required property var updates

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

    visible: !updates.hiddenByChoice
    Layout.minimumWidth: !visible ? 0 : vertical ? across : along
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: !visible ? 0 : vertical ? along : across
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Updates: %1").arg(updates.summary.toLowerCase())
    Accessible.description: updates.toolTipSubText

    // Remembering the state at press time stops a click that closes the popup
    // (it loses focus first) from opening it again straight away.
    onPressed: mouse => {
        if (mouse.button === Qt.LeftButton) {
            wasExpanded = updates.expanded;
        }
    }
    onClicked: mouse => {
        if (mouse.button === Qt.RightButton) {
            openMenu(mouse.x, mouse.y);
        } else {
            updates.expanded = !wasExpanded;
        }
    }

    // A right click gives the short list Windows gives its corner icons.
    // It opens in a window of its own, above the taskbar, as the taskbar is
    // too short to hold it, or beside a rail at the left or right.
    function openMenu(px: real, py: real): void {
        menu.entries = [
            { text: qsTr("Check for updates"), icon: "refresh", enabled: updates.canCheck && !updates.checkRunning,
                run: () => updates.checkNow() },
            { text: qsTr("Update settings"), icon: "menu-settings", run: () => updates.openUpdates() }
        ];
        if (button.vertical) {
            const at = WildOS.TaskbarStyle.popupPosition(button, menu.implicitWidth, menu.implicitHeight, px, py);
            menu.x = Math.round(at.x);
            menu.y = Math.round(at.y);
        } else {
            const scene = button.mapToItem(null, 0, 0);
            menu.x = Math.round(px - menu.implicitWidth / 2);
            menu.y = Math.round(-scene.y - 12 - menu.implicitHeight);
        }
        menu.open();
    }

    UI.Menu {
        id: menu
        popupType: T.Popup.Window
        minimumWidth: 220
    }

    Rectangle {
        anchors.centerIn: parent
        width: button.vertical ? Math.round(40 * button.s) : button.hover
        height: button.vertical ? button.hover : Math.round(40 * button.s)
        radius: 8 * button.s
        // Fades in on hover and clears at once, so moving along a list
        // never lights two items. It comes before the colour so it sees
        // the change in hover first.
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : button.updates.expanded ? UI.Style.surfaceSelected : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    readonly property color ink: button.updates.failed ? UI.Style.warning : UI.Style.dark ? "#ffffff" : UI.Style.iconInk
    // The arrows only while updates wait or the last check failed, and
    // before the first read; the Orbit ring for everything else.
    readonly property bool arrows: !button.updates.loaded || button.updates.phase === "na"
        || ((button.updates.ready || button.updates.failed) && !button.updates.busy && !button.updates.finishing)

    UI.Glyph {
        id: icon
        visible: button.arrows
        anchors.centerIn: parent
        width: Math.round(14 * button.s)
        height: Math.round(14 * button.s)
        path: "M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8M21 3v5h-5M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16M8 16H3v5"
        // The shield's line weight at 16 px, drawn at 14.
        strokeWidth: 2.3
        color: button.ink
    }

    UI.UpdateOrbit {
        id: orbit
        visible: !button.arrows
        anchors.centerIn: parent
        width: Math.round(14 * button.s)
        height: Math.round(14 * button.s)
        color: button.ink
        stage: button.updates.installing ? button.updates.stage
            : button.updates.phase === "checking" ? "checking"
            : "done"
        stageProgress: button.updates.installing ? button.updates.stageProgress : -1
        // Queued, or waiting for apt's lock or the password: still.
        running: button.updates.phase !== "installing" || button.updates.working
        // The tick draws when an update finishes here; at start-up it is
        // simply there.
        settled: !button.updates.ranHere
    }

    // Updates are waiting: amber when one of them fixes a security problem.
    Rectangle {
        visible: button.updates.ready
        x: icon.x + icon.width - width + 1
        y: icon.y - 1
        width: Math.round(8 * button.s)
        height: width
        radius: width / 2
        color: button.updates.securityCount > 0 ? UI.Style.warning : UI.Style.accent
    }
}
