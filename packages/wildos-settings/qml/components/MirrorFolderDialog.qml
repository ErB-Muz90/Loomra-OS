import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import WildOS.Settings
import WildOS.UI as UI

// "Mirror a folder": the folder, a switch for each linked device that can
// mirror, which way changes go, and whether to wait for a network marked
// Home. The same dialog changes a folder already mirrored (openFor), with
// the folder itself fixed.
UI.Dialog {
    id: dialog

    // The folder being changed, or null for a new one.
    property var editing: null
    property url folderUrl
    // Device id to whether it is switched on.
    property var chosen: ({})
    property string mode: "both"
    property bool trustedOnly: true
    property string error

    readonly property string folderPath: folderUrl.toString().length > 0 ? MirroredFolders.localPath(folderUrl) : ""
    readonly property string folderName: folderPath.length > 0 ? folderPath.substring(folderPath.lastIndexOf("/") + 1) : ""
    readonly property string folderProblem: editing || folderPath.length === 0 ? "" : MirroredFolders.problem(folderUrl)
    readonly property var chosenIds: Object.keys(chosen).filter(id => chosen[id])
    // Devices that can mirror, plus any this folder has that is out of
    // reach right now, so a change never drops one by accident.
    readonly property var deviceList: {
        const list = MirroredFolders.devices.slice();
        if (editing) {
            for (const d of editing.devices || []) {
                if (!list.some(x => x.id === d.id)) {
                    list.push(d);
                }
            }
        }
        return list;
    }
    readonly property bool ready: (editing || (folderPath.length > 0 && folderProblem.length === 0)) && chosenIds.length > 0

    // deviceId: the device whose page it was opened from, switched on.
    function openNew(deviceId) {
        editing = null;
        folderUrl = "";
        const pick = {};
        // With one linked PC there is nothing to choose.
        if (MirroredFolders.devices.length === 1) {
            pick[MirroredFolders.devices[0].id] = true;
        }
        if (deviceId && MirroredFolders.devices.some(d => d.id === deviceId)) {
            pick[deviceId] = true;
        }
        chosen = pick;
        mode = "both";
        trustedOnly = true;
        error = "";
        open();
    }

    function openFor(folder) {
        editing = folder;
        folderUrl = "file://" + folder.path;
        const pick = {};
        for (const d of folder.devices || []) {
            pick[d.id] = true;
        }
        chosen = pick;
        mode = folder.mode;
        trustedOnly = folder.trustedOnly;
        error = "";
        open();
    }

    function setChosen(id, on) {
        const next = Object.assign({}, chosen);
        next[id] = on;
        chosen = next;
    }

    function submit() {
        if (!ready) {
            return;
        }
        error = "";
        if (editing) {
            MirroredFolders.change(editing.id, chosenIds, mode, trustedOnly);
        } else {
            MirroredFolders.add(folderUrl, chosenIds, mode, trustedOnly);
        }
    }

    size: "large"
    title: editing ? qsTr("Change how %1 is mirrored").arg(editing.name) : qsTr("Mirror a folder")
    text: qsTr("Mirroring keeps folders the same on each device. It is not a backup.")

    Connections {
        target: MirroredFolders
        function onDone(what) {
            if ((what === "add" || what === "change") && dialog.opened) {
                dialog.close();
            }
        }
        function onFailed(message) {
            if (dialog.opened) {
                dialog.error = message;
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        implicitHeight: rows.implicitHeight

        Column {
            id: rows
            width: parent.width

            UI.SettingRow {
                width: parent.width
                iconName: "folder"
                title: qsTr("Folder")
                description: dialog.folderPath.length > 0 ? dialog.folderName : qsTr("No folder chosen yet")
                descriptionColor: dialog.folderProblem.length > 0 ? UI.Style.warning : UI.Style.inkMuted

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !dialog.editing
                    text: dialog.folderPath.length > 0 ? qsTr("Change") : qsTr("Choose")
                    onClicked: folderPicker.open()
                }
            }

            Repeater {
                model: dialog.deviceList

                delegate: UI.SettingRow {
                    id: deviceRow
                    required property var modelData

                    width: parent.width
                    iconName: "computer"
                    title: modelData.name
                    description: modelData.reachable ? qsTr("On this network") : qsTr("Not on this network right now. It catches up when it is")

                    UI.Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: dialog.chosen[deviceRow.modelData.id] === true
                        onToggled: dialog.setChosen(deviceRow.modelData.id, checked)
                    }
                }
            }

            UI.SettingRow {
                width: parent.width
                iconName: "swap"
                title: qsTr("Changes go")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    model: [
                        { value: "both", text: qsTr("Both ways") },
                        { value: "send", text: qsTr("From this PC only") },
                        { value: "receive", text: qsTr("To this PC only") }
                    ]
                    currentIndex: model.findIndex(o => o.value === dialog.mode)
                    onActivated: dialog.mode = currentValue
                }
            }

            UI.SettingRow {
                width: parent.width
                iconName: "shield"
                title: qsTr("Only on networks I trust")
                description: qsTr("Waits until this PC is on a network marked Home")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: dialog.trustedOnly
                    onToggled: dialog.trustedOnly = checked
                }
            }
        }
    }

    UI.Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: dialog.error.length > 0 ? dialog.error : dialog.folderProblem
        color: UI.Style.warning
        size: 13
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    FolderDialog {
        id: folderPicker
        title: qsTr("Choose a folder to mirror")
        currentFolder: "file://" + MirroredFolders.homePath
        onAccepted: {
            dialog.error = "";
            dialog.folderUrl = selectedFolder;
        }
    }

    buttons: [
        UI.Button {
            kind: "primary"
            text: dialog.editing ? qsTr("Save") : qsTr("Mirror")
            enabled: dialog.ready
            onClicked: dialog.submit()
        },
        UI.Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        }
    ]
}
