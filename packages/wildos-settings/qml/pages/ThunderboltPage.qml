import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Thunderbolt: the docks, drives and screens plugged into a Thunderbolt or
// USB4 port. A new device stays shut out until someone allows it, as a
// device on these ports can reach the PC's memory; once allowed it is
// remembered until forgotten.
//
// Kicksecure keeps the Thunderbolt driver from loading at all, so until it
// is turned on here the ports work only for plain USB and screens, and
// boltd sees no controller. The switch shows whenever one is in the PC.
PageScroll {
    id: page

    readonly property bool on: Thunderbolt.turnedOn || Thunderbolt.driverLoaded
    readonly property bool hasController: Thunderbolt.controllerFound || Thunderbolt.hasPorts
    readonly property bool usable: page.on && Thunderbolt.available && Thunderbolt.hasPorts && !Thunderbolt.firmwareOff

    Component.onCompleted: Thunderbolt.reload()

    function statusText(device) {
        switch (device.status) {
        case "authorized": return device.stored ? qsTr("Connected, allowed") : qsTr("Connected, allowed until it is unplugged");
        case "connected": return qsTr("Waiting to be allowed");
        case "authorizing": return qsTr("Allowing");
        case "auth-error": return qsTr("Could not be allowed");
        case "connecting": return qsTr("Connecting");
        case "disconnected": return qsTr("Not connected, allowed when plugged in");
        default: return qsTr("Not ready");
        }
    }

    Connections {
        target: Thunderbolt
        function onFailed(title, reason) {
            notice.show(title, reason, true);
        }
    }

    Notice {
        id: notice
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.hasController || page.on

        Column {
            width: parent.width

            UI.SettingRow {
                minHeight: 64
                iconName: "bolt"
                title: qsTr("Thunderbolt and USB4")
                description: Thunderbolt.switching ? (page.on ? qsTr("Turning off") : qsTr("Turning on"))
                    : page.on ? qsTr("Docks, drives, screens and graphics cards on Thunderbolt and USB4 work. Any that need your OK are listed below.")
                    : qsTr("Off, so only USB devices and screens work on these ports. Turn it on to use docks, fast drives and other Thunderbolt or USB4 devices.")
                status: page.on ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: page.on
                    enabled: !Thunderbolt.switching
                    Accessible.name: qsTr("Thunderbolt and USB4")
                    onToggled: Thunderbolt.setTurnedOn(checked)
                }
            }
        }
    }

    StatusCard {
        visible: page.on ? Thunderbolt.firmwareOff : !page.hasController
        iconName: "bolt"
        warning: true
        title: Thunderbolt.firmwareOff ? qsTr("Thunderbolt is turned off in this PC's firmware") : qsTr("This PC has no Thunderbolt ports")
        description: Thunderbolt.firmwareOff ? qsTr("Turn on Thunderbolt support in the PC's UEFI settings to use Thunderbolt devices.")
            : ""
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.usable
        spacing: 10

        SectionTitle {
            text: qsTr("Devices")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    id: deviceList
                    model: Thunderbolt.devices

                    UI.SettingRow {
                        id: deviceRow
                        required property var modelData
                        readonly property bool busy: Thunderbolt.busy === modelData.uid || modelData.status === "authorizing"
                        iconName: "bolt"
                        title: modelData.vendor && modelData.vendor.length > 0 ? modelData.vendor + " " + modelData.name : modelData.name
                        description: page.statusText(modelData)
                        descriptionColor: modelData.status === "connected" || modelData.status === "auth-error" ? UI.Style.warning : UI.Style.inkMuted

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: deviceRow.modelData.status === "connected" || deviceRow.modelData.status === "auth-error"
                                || (deviceRow.modelData.status === "authorized" && !deviceRow.modelData.stored)
                            kind: deviceRow.modelData.status === "authorized" ? "secondary" : "primary"
                            text: deviceRow.modelData.status === "authorized" ? qsTr("Always allow") : qsTr("Allow")
                            busy: deviceRow.busy
                            enabled: Thunderbolt.busy.length === 0
                            onClicked: Thunderbolt.allow(deviceRow.modelData.uid)
                        }

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: deviceRow.modelData.stored === true
                            text: qsTr("Forget")
                            busy: deviceRow.busy
                            enabled: Thunderbolt.busy.length === 0
                            onClicked: Thunderbolt.forget(deviceRow.modelData.uid)
                        }
                    }
                }

                UI.SettingRow {
                    visible: deviceList.count === 0
                    title: qsTr("No Thunderbolt devices connected")
                    description: qsTr("Plug in a dock or other Thunderbolt device and it appears here.")
                }
            }
        }
    }
}
