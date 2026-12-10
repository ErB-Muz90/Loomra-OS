import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Review for a mirrored folder: each file that was changed on two devices
// before they could compare, with both copies to open and the choice of
// which to keep. Nothing is decided without asking; the copy let go goes
// to the bin.
UI.Dialog {
    id: dialog

    property string folderId
    readonly property var folder: MirroredFolders.folders.find(f => f.id === folderId) || null
    readonly property var conflicts: folder ? folder.conflicts || [] : []

    function openFor(id) {
        folderId = id;
        open();
    }

    function fileName(path) {
        return path.substring(path.lastIndexOf("/") + 1);
    }

    // Closes once everything is settled.
    onConflictsChanged: if (opened && conflicts.length === 0) close()

    size: "large"
    title: qsTr("Changed on both devices")
    text: qsTr("These files were changed on two devices before they could catch up with each other, so both copies were kept. Open them to compare, then keep one or both.")

    Repeater {
        model: dialog.conflicts

        delegate: UI.Card {
            id: entry
            required property var modelData

            Layout.fillWidth: true
            implicitHeight: entryRows.implicitHeight

            Column {
                id: entryRows
                width: parent.width

                UI.SettingRow {
                    width: parent.width
                    iconName: "document"
                    title: dialog.fileName(entry.modelData.original)
                    description: qsTr("The copy that kept the name")

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Open")
                        onClicked: MirroredFolders.openFile(dialog.folder.path + "/" + entry.modelData.original)
                    }
                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Keep this one")
                        onClicked: MirroredFolders.resolve(dialog.folderId, entry.modelData.copy, "original")
                    }
                }

                UI.SettingRow {
                    width: parent.width
                    iconName: "duplicate"
                    title: dialog.fileName(entry.modelData.copy)
                    description: qsTr("The changes made on %1").arg(entry.modelData.device)

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Open")
                        onClicked: MirroredFolders.openFile(dialog.folder.path + "/" + entry.modelData.copy)
                    }
                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Keep this one")
                        onClicked: MirroredFolders.resolve(dialog.folderId, entry.modelData.copy, "copy")
                    }
                }

                UI.SettingRow {
                    width: parent.width
                    title: qsTr("Keep both")
                    description: qsTr("Both files stay, each under its own name")

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Keep both")
                        onClicked: MirroredFolders.resolve(dialog.folderId, entry.modelData.copy, "both")
                    }
                }
            }
        }
    }

    buttons: [
        UI.Button {
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}
