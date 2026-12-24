import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Send to > PC nearby: Loomra OS PCs on this network that are not linked to
// this one, found only while this is open. The PC picked asks its person
// first and nothing is sent until they accept; the link's notifications
// say how it went.
UI.Dialog {
    id: dialog

    property var urls: []

    title: qsTr("Send to a PC nearby")
    text: qsTr("Loomra OS PCs on this network that aren't linked to this one. The other PC asks before anything arrives.")

    function show(files) {
        urls = files;
        LinkedDevices.startLooking();
        open();
    }

    onClosed: LinkedDevices.stopLooking()

    RowLayout {
        Layout.fillWidth: true
        visible: LinkedDevices.nearby.length === 0
        spacing: 10

        UI.Spinner {
            running: dialog.visible
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("Looking for PCs nearby. They need Loomra OS, and this network marked Home on both.")
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    Repeater {
        model: LinkedDevices.nearby

        delegate: UI.ListRow {
            id: nearbyRow
            required property var modelData

            Layout.fillWidth: true
            iconName: "desktop"
            title: nearbyRow.modelData.name
            description: nearbyRow.modelData.address

            UI.Button {
                anchors.verticalCenter: parent.verticalCenter
                kind: "primary"
                text: qsTr("Send")
                onClicked: {
                    LinkedDevices.offer(nearbyRow.modelData.id, dialog.urls);
                    dialog.close();
                }
            }
        }
    }

    buttons: [
        UI.Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        }
    ]
}
