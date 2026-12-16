pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Collection > Manage collection: the folders Gallery shows, each with a
// way to take it off, and Add folder, as Gallery locations on Windows.
UI.Dialog {
    id: dialog

    // The Files window, so the folder chooser opens over it.
    property var hostWindow: null

    title: qsTr("Gallery locations")
    text: qsTr("Gallery shows the pictures and videos in these folders and every folder inside them.")

    UI.Label {
        Layout.fillWidth: true
        visible: Gallery.folders.length === 0
        text: qsTr("No folders yet.")
        color: UI.Style.inkMuted
    }

    Repeater {
        model: Gallery.folders

        delegate: RowLayout {
            id: entry

            required property var modelData

            Layout.fillWidth: true
            spacing: 12

            UI.Icon {
                Layout.alignment: Qt.AlignVCenter
                name: "folder"
                size: 18
                strokeWidth: 1.8
                color: UI.Style.ink
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                UI.Label {
                    Layout.fillWidth: true
                    text: entry.modelData.name
                    font.weight: UI.Style.weightMedium
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: entry.modelData.location
                    font.pixelSize: UI.Style.px(12)
                    color: UI.Style.inkMuted
                }
            }

            UI.Button {
                text: qsTr("Remove")
                Accessible.name: qsTr("Remove %1").arg(entry.modelData.name)
                onClicked: Gallery.removeFolder(entry.modelData.url)
            }
        }
    }

    buttons: [
        UI.Button {
            text: qsTr("Add folder")
            onClicked: Gallery.chooseFolder(dialog.hostWindow)
        },
        UI.Button {
            kind: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
