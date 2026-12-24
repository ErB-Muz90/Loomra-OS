import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The tray button from the design's taskbar: network, volume and battery
// glyphs together in one 44 px tall button with 12 px padding and gaps. On a
// rail down the left or right edge they stack instead, in a button about
// 44 px wide and as tall as the stack and its padding.
MouseArea {
    id: button

    required property var quick

    property bool wasExpanded: false

    readonly property bool showVolume: quick.audio !== null && quick.audio.available
    readonly property bool showBattery: quick.power !== null && quick.power.hasBattery
    // The taskbar's size: 1 at Standard, the button in proportion.
    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property bool vertical: WildOS.TaskbarStyle.vertical

    Layout.minimumWidth: vertical ? 0 : row.implicitWidth + Math.round(24 * s)
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: vertical ? row.implicitHeight + Math.round(24 * s) : Math.round(44 * s)
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY

    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Network, volume and battery")
    Accessible.description: quick.tooltipLines.join(". ")

    // Remembering the state at press time stops a click that closes the popup
    // (it loses focus first) from opening it again straight away.
    onPressed: wasExpanded = quick.expanded
    onClicked: mouse => {
        if (mouse.button === Qt.MiddleButton) {
            quick.audio?.toggleMute();
        } else if (mouse.button === Qt.RightButton) {
            openMenu(mouse.x, mouse.y);
        } else {
            quick.expanded = !wasExpanded;
        }
    }

    // Which glyph a right click was meant for: the one under the pointer,
    // or in the padding and gaps the nearest one along the row, so every
    // spot on the button still opens a menu. The centre is along the row,
    // where the menu lines up.
    function nearestPart(px: real, py: real): var {
        const parts = [["network", networkIcon]];
        if (volumeIcon.visible) {
            parts.push(["sound", volumeIcon]);
        }
        if (batteryIcon.visible) {
            parts.push(["battery", batteryIcon]);
        }
        if (batteryLabel.visible) {
            parts.push(["battery", batteryLabel]);
        }
        let best = { name: "network", centre: vertical ? py : px };
        let bestDistance = Number.POSITIVE_INFINITY;
        for (const [name, item] of parts) {
            const at = item.mapToItem(button, 0, 0);
            const start = vertical ? at.y : at.x;
            const length = vertical ? item.height : item.width;
            const pos = vertical ? py : px;
            const distance = pos < start ? start - pos : pos > start + length ? pos - start - length : 0;
            if (distance < bestDistance) {
                best = { name: name, centre: start + length / 2 };
                bestDistance = distance;
            }
        }
        return best;
    }

    function partAt(px: real, py: real): string {
        return nearestPart(px, py).name;
    }

    // Windows 11 gives each tray glyph its own right-click menu. Left click
    // still opens quick settings whichever glyph it lands on.
    function menuEntries(part: string): var {
        if (part === "network") {
            return networkEntries();
        }
        if (part === "battery") {
            return batteryEntries();
        }
        return soundEntries();
    }

    // The connection in use, as a heading, then the way to its settings.
    // Loomra OS has no network troubleshooter, so the board's Diagnose row is
    // left out.
    function networkEntries(): var {
        const net = quick.network;
        let summary = quick.connectionWords;
        if (net && net.flightMode && !quick.connected) {
            summary = qsTr("Flight mode is on");
        } else if (quick.connected) {
            const where = net.wifiConnected ? net.activeWifiName : qsTr("Ethernet");
            summary = net.portal ? qsTr("%1, sign-in needed").arg(where)
                : net.internetKnown && !net.internet ? qsTr("%1, no internet").arg(where)
                : qsTr("%1, connected").arg(where);
        }
        const entries = [{ header: summary }];
        if (net && net.portal) {
            entries.push({ text: qsTr("Open sign-in page"), icon: "globe", run: () => Qt.openUrlExternally(net.networkCheckUrl) });
        }
        entries.push({ text: qsTr("Network and internet settings"), icon: "menu-settings", run: () => quick.openSettings("network") });
        return entries;
    }

    // MenusShell.dc "Tray icon": the sound outputs, the volume mixer and
    // Sound settings.
    function soundEntries(): var {
        const entries = [];
        const outputs = showVolume ? quick.audio.outputs() : [];
        if (outputs.length > 0) {
            entries.push({ text: qsTr("Output"), icon: "menu-output", submenuWidth: 220, submenu: outputs.map(output => ({
                text: output.name,
                checked: output.current,
                run: () => output.device.default = true
            })) });
            entries.push({ separator: true });
        }
        entries.push({ text: qsTr("Open volume mixer"), icon: "menu-volume-mixer", run: () => quick.openSettings("volumemixer") });
        entries.push({ text: qsTr("Sound settings"), icon: "menu-settings", run: () => quick.openSettings("sound") });
        return entries;
    }

    // Battery saver is the power-saver mode, as Settings > Power and battery
    // describes it, so turning it off goes back to Balanced.
    function batteryEntries(): var {
        const entries = [];
        const power = quick.power;
        const modes = power && power.powerModesAvailable ? power.powerModes : [];
        if (modes.includes("power-saver")) {
            const saving = power.powerMode === "power-saver";
            const otherwise = modes.includes("balanced") ? "balanced" : modes.find(mode => mode !== "power-saver");
            if (!saving || otherwise) {
                entries.push({ text: qsTr("Battery saver"), icon: "battery", checked: saving, run: () => power.setPowerMode(saving ? otherwise : "power-saver") });
                entries.push({ separator: true });
            }
        }
        entries.push({ text: qsTr("Power and battery settings"), icon: "menu-settings", run: () => quick.openSettings("power") });
        return entries;
    }

    // On a bar it sits 12 px above the taskbar, centred on the icon and
    // kept 12 px inside the screen, so it is in the same place however
    // often it is opened. On a rail it opens beside the bar, level with
    // the icon.
    function openMenu(px: real, py: real): void {
        const part = nearestPart(px, py);
        menu.entries = menuEntries(part.name);
        // The rows of a menu that isn't showing are not laid out, so until
        // they are, its height is the last menu's and it would open too
        // high or too low.
        menu.contentItem.forceLayout();
        const width = menu.implicitWidth;
        const height = menu.implicitHeight;
        if (vertical) {
            const place = WildOS.TaskbarStyle.popupPosition(button, width, height, px, part.centre);
            menu.x = Math.round(place.x);
            menu.y = Math.round(place.y);
        } else {
            // A menu pushed past the screen's edge is narrowed to fit,
            // which cut its longest row short.
            const scene = button.mapToItem(null, 0, 0);
            const global = button.mapToGlobal(0, 0);
            const screenLeft = button.Screen.virtualX + 12;
            const screenRight = button.Screen.virtualX + button.Screen.width - 12;
            const left = Math.max(screenLeft, Math.min(screenRight - width, global.x + part.centre - width / 2));
            menu.x = Math.round(left - global.x);
            // Bound to the height, so a menu that grows or shrinks once it
            // shows keeps its foot above the taskbar instead of reaching
            // over it.
            const top = -scene.y - 12;
            menu.y = Qt.binding(() => Math.round(top - menu.implicitHeight));
        }
        menu.open();
    }

    UI.Menu {
        id: menu
        popupType: T.Popup.Window
        minimumWidth: 220
    }

    // Scrolling over the button changes the volume, as it does over the stock
    // volume icon, and with Ctrl held the brightness of the screens.
    onWheel: wheel => {
        const delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : -wheel.angleDelta.x;
        if (wheel.modifiers & Qt.ControlModifier) {
            quick.stepBrightness(delta, "");
            return;
        }
        if (!showVolume) {
            return;
        }
        const step = Math.abs(delta) >= 120 ? 5 * Math.round(delta / 120) : delta / 24;
        quick.audio.setPercent(Math.max(0, Math.min(100, Math.round(quick.audio.percent + step))));
    }

    Rectangle {
        anchors.centerIn: parent
        width: button.vertical ? Math.min(parent.width, Math.round(44 * button.s)) : parent.width
        height: button.vertical ? parent.height : Math.round(44 * button.s)
        radius: 12 * button.s
        // Fades in on hover and clears at once, so moving along a list
        // never lights two items. It comes before the colour so it sees
        // the change in hover first.
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : quick.expanded ? UI.Style.surfaceSelected : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    // A grid of one row, or of one column on a rail. Left to right with no
    // column limit it lays out exactly as a row does.
    GridLayout {
        id: row
        anchors.centerIn: parent
        flow: button.vertical ? GridLayout.TopToBottom : GridLayout.LeftToRight
        columnSpacing: Math.round(12 * button.s)
        rowSpacing: Math.round(12 * button.s)

        Item {
            id: networkIcon
            Layout.alignment: button.vertical ? Qt.AlignHCenter : 0
            Layout.preferredWidth: Math.round(18 * button.s)
            Layout.preferredHeight: Math.round(18 * button.s)

            WifiGlyph {
                anchors.fill: parent
                visible: button.quick.networkKind === "wifi"
                bars: button.quick.wifiBars
                opacity: button.quick.network && button.quick.network.connecting ? 0.6 : 1
            }
            UI.Glyph {
                anchors.fill: parent
                visible: button.quick.networkKind === "wired"
                path: Icons.ethernet
                fillPath: Icons.ethernetPlug
                color: UI.Style.iconInk
            }
            UI.Glyph {
                anchors.fill: parent
                visible: button.quick.networkKind === "flight"
                path: Icons.flight
                color: UI.Style.iconInk
            }
            // No connection: a globe struck through, as Windows 11 shows.
            UI.Glyph {
                anchors.fill: parent
                visible: button.quick.networkKind === "offline"
                path: Icons.globe + Icons.slash
                color: UI.Style.iconInk
                strokeWidth: 1.8
            }
        }

        // Always there, with a cross when there is nothing to play sound on.
        VolumeGlyph {
            id: volumeIcon
            Layout.alignment: button.vertical ? Qt.AlignHCenter : 0
            Layout.preferredWidth: Math.round(18 * button.s)
            Layout.preferredHeight: Math.round(18 * button.s)
            percent: button.quick.audio ? button.quick.audio.percent : 0
            muted: !button.showVolume || button.quick.audio.muted
            color: UI.Style.iconInk
        }

        BatteryGlyph {
            id: batteryIcon
            visible: button.showBattery
            Layout.alignment: button.vertical ? Qt.AlignHCenter : 0
            Layout.preferredWidth: Math.round(22 * button.s)
            Layout.preferredHeight: Math.round(18 * button.s)
            percent: button.quick.power ? button.quick.power.percent : 0
            // The bolt shows whenever the charger is in, as on Windows: a full
            // battery, or one held at a charge limit, isn't charging but is
            // still plugged in.
            charging: button.quick.power ? button.quick.power.pluggedIn : false
            low: button.quick.batteryLow
        }

        UI.Label {
            id: batteryLabel
            visible: button.showBattery && WildOS.TaskbarStyle.batteryPercent
            // Under the battery on a rail, closer to it than the gap between
            // glyphs, as it is beside it on a bar.
            Layout.alignment: button.vertical ? Qt.AlignHCenter : 0
            Layout.leftMargin: button.vertical ? 0 : Math.round(-4 * button.s)
            Layout.topMargin: button.vertical ? Math.round(-6 * button.s) : 0
            text: (button.quick.power ? button.quick.power.percent : 0) + "%"
            size: 12 * button.s
            font.features: { "tnum": 1 }
            color: UI.Style.iconInk
        }
    }
}
