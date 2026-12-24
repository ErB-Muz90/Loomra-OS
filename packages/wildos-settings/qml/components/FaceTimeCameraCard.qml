import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI
import WildOS.Settings

// A Mac's FaceTime HD camera, at the top of Devices while it is being set
// up or needs a restart, and with Remove driver once it is installed. Linux
// has no driver for it and it needs Apple's own firmware, so Loomra OS
// fetches both when asked; the camera's row in the list asks.
ColumnLayout {
    id: card

    Layout.fillWidth: true
    spacing: 10
    visible: FaceTimeCamera.busy || FaceTimeCamera.error.length > 0 || FaceTimeCamera.restartNeeded
        || (FaceTimeCamera.present && FaceTimeCamera.installed)

    StatusCard {
        visible: !FaceTimeCamera.restartNeeded && (FaceTimeCamera.busy || FaceTimeCamera.error.length > 0)
        iconName: "camera"
        warning: !FaceTimeCamera.busy
        spinning: FaceTimeCamera.busy
        title: FaceTimeCamera.busy ? FaceTimeCamera.step : qsTr("FaceTime HD camera")
        description: FaceTimeCamera.busy ? qsTr("This takes a minute or two.") : FaceTimeCamera.error

        UI.Button {
            visible: !FaceTimeCamera.busy && !FaceTimeCamera.installed
            kind: "primary"
            text: qsTr("Try again")
            onClicked: FaceTimeCamera.install()
        }
    }

    // Secure Boot: the driver was built on this PC, so the firmware has to be
    // told to trust this PC's key. It asks once, at the next restart.
    UI.Card {
        Layout.fillWidth: true
        visible: !FaceTimeCamera.busy && FaceTimeCamera.restartNeeded && FaceTimeCamera.enrolCode.length > 0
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
                text: qsTr("Secure Boot is on, so your Mac needs to trust the key that signed the camera's driver. When it restarts, a blue screen appears before Loomra OS. Press a key to continue, then choose Enroll MOK, Continue and Yes, type this code and press Enter, then choose Reboot.")
                wrapMode: Text.WordWrap
                color: UI.Style.inkMuted
            }

            UI.Label {
                text: FaceTimeCamera.enrolCode
                size: 28
                font.weight: UI.Style.weightSemiBold
                font.letterSpacing: 3
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Nothing appears on screen as you type it. If the blue screen goes by, the camera stays off until the key is enrolled. Remove the driver and get it again from here for a new code.")
                size: 13
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: !FaceTimeCamera.busy && FaceTimeCamera.restartNeeded

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "restart"
                title: qsTr("Restart to finish")
                description: qsTr("The camera starts after the restart.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Restart now")
                    onClicked: FaceTimeCamera.restart()
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: FaceTimeCamera.installed && !FaceTimeCamera.busy && !FaceTimeCamera.restartNeeded

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "camera"
                title: qsTr("FaceTime HD camera")
                description: FaceTimeCamera.working
                    ? qsTr("Ready. Your apps can use the camera now.")
                    : qsTr("Driver installed, but the camera didn't start. Restart your Mac to try again.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Remove driver")
                    onClicked: FaceTimeCamera.remove()
                }
            }
        }
    }
}
