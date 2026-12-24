import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// The Xbox Wireless Adapter, at the top of Game controllers when one is
// plugged in or its driver is installed. Linux has no driver for it and it
// needs Microsoft's own firmware, so Loomra OS fetches both when asked.
ColumnLayout {
    id: card

    readonly property bool needsDriver: XboxAdapter.present && !XboxAdapter.installed

    Layout.fillWidth: true
    spacing: 10
    visible: XboxAdapter.present || XboxAdapter.installed || XboxAdapter.busy || XboxAdapter.error.length > 0

    Timer {
        interval: 2000
        repeat: true
        running: !XboxAdapter.busy
        onTriggered: XboxAdapter.refresh()
    }

    StatusCard {
        visible: !XboxAdapter.restartNeeded && (XboxAdapter.busy || XboxAdapter.error.length > 0 || card.needsDriver)
        iconName: "games"
        warning: !XboxAdapter.busy
        spinning: XboxAdapter.busy
        title: XboxAdapter.busy ? XboxAdapter.step
            : XboxAdapter.installed ? qsTr("Xbox Wireless Adapter")
            : qsTr("Your Xbox Wireless Adapter needs a driver")
        description: XboxAdapter.busy ? qsTr("This takes a minute or two.")
            : XboxAdapter.error.length > 0 ? XboxAdapter.error
            : qsTr("Loomra OS can download it for you. The adapter also needs its own software, which comes from Microsoft.")

        UI.Button {
            visible: !XboxAdapter.busy && !XboxAdapter.installed
            kind: "primary"
            text: qsTr("Get driver")
            onClicked: XboxAdapter.install()
        }
    }

    // Secure Boot: the driver was built on this PC, so the firmware has to be
    // told to trust this PC's key. It asks once, at the next restart.
    UI.Card {
        Layout.fillWidth: true
        visible: !XboxAdapter.busy && XboxAdapter.restartNeeded && XboxAdapter.enrolCode.length > 0
        padding: 18

        ColumnLayout {
            width: parent.width
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("One more step at the next restart")
                font.weight: UI.Style.weightSemiBold
                wrapMode: Text.WordWrap
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Secure Boot is on, so your PC needs to trust the key that signed the adapter's driver. When it restarts, a blue screen appears before Loomra OS. Press a key to continue, then choose Enroll MOK, Continue and Yes, type this code and press Enter, then choose Reboot.")
                wrapMode: Text.WordWrap
                color: UI.Style.inkMuted
            }

            UI.Label {
                text: XboxAdapter.enrolCode
                size: 28
                font.weight: UI.Style.weightSemiBold
                font.letterSpacing: 3
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Nothing appears on screen as you type it. If the blue screen goes by, the adapter stays off until the key is enrolled. Remove the driver and get it again from here for a new code.")
                size: 13
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: !XboxAdapter.busy && XboxAdapter.restartNeeded

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "restart"
                title: qsTr("Restart to finish")
                description: qsTr("The adapter starts after the restart.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Restart now")
                    onClicked: XboxAdapter.restart()
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: XboxAdapter.installed && !XboxAdapter.busy && !XboxAdapter.restartNeeded

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "games"
                title: qsTr("Xbox Wireless Adapter")
                description: XboxAdapter.working
                    ? qsTr("Ready. To connect a controller, press the button on the adapter, then hold the pair button on the controller until its Xbox button flashes fast.")
                    : XboxAdapter.present ? qsTr("Unplug the adapter and plug it back in to start it.")
                    : qsTr("Driver installed. Plug in the adapter to use it.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Remove driver")
                    onClicked: XboxAdapter.remove()
                }
            }
        }
    }
}
