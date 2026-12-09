pragma ComponentBehavior: Bound

import QtQuick
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasma5support as P5Support
import org.wildos.shell as WildOS

// Windows 11's input indicator, left of Wi-Fi, sound and battery: the
// keyboard language in use as a short label ("ENG" over "UK"), and a
// flyout listing every keyboard and typing method to switch to. It is an
// option (Settings > Personalisation > Taskbar, wildosrc [Taskbar]
// InputIndicator), and like on Windows it takes no room with only one
// keyboard. Win+Space switches too, with its own pop-up.
PlasmoidItem {
    id: indicator

    // Undefined between an update and the next sign-in, while the shell
    // running is the one from before the indicator existed.
    readonly property var keyboard: WildOS.KeyboardName
    readonly property var layouts: keyboard && keyboard.layouts ? keyboard.layouts : []
    readonly property int current: keyboard && keyboard.current !== undefined ? keyboard.current : -1
    readonly property var layout: current >= 0 && current < layouts.length ? layouts[current] : null
    readonly property bool wanted: WildOS.TaskbarStyle.inputIndicator === true && layouts.length > 1

    function choose(index: int): void {
        if (index !== current) {
            keyboard.choose(index);
        }
        expanded = false;
    }

    P5Support.DataSource {
        id: shell
        engine: "executable"
        onNewData: source => disconnectSource(source)
    }

    function openSettings(): void {
        shell.connectSource("setsid -f wildos-settings --page keyboard >/dev/null 2>&1 #" + Date.now());
        expanded = false;
    }

    onWantedChanged: {
        if (!wanted) {
            expanded = false;
        }
    }

    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    Plasmoid.icon: "input-keyboard"
    Plasmoid.title: qsTr("Input indicator")
    Plasmoid.status: wanted ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.HiddenStatus
    toolTipMainText: layout ? layout.name : qsTr("Keyboard")
    toolTipSubText: qsTr("To switch, press Windows key + Space")

    preferredRepresentation: compactRepresentation
    compactRepresentation: IndicatorButton {
        indicator: indicator
    }
    fullRepresentation: Flyout {
        indicator: indicator
    }

    Component.onCompleted: {
        if (Plasmoid.hasOwnProperty("activationTogglesExpanded")) {
            Plasmoid.activationTogglesExpanded = true;
        }
    }
}
