import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Settings > Linked devices > Mirrored folders: each folder kept the same
// on this PC and the linked devices chosen for it, with what it is doing
// now, and the button that adds another. wildos-link does the work
// (MirroredFolders); folders it shares with a device that went out of
// reach wait for it, and files changed on both sides are kept twice and
// listed for review.
PageScroll {
    id: page

    // Opened from one linked device's page: its folders only, and it is
    // already switched on in Add.
    property string deviceId
    readonly property var device: deviceId.length > 0 ? MirroredFolders.devices.find(d => d.id === deviceId) || null : null
    readonly property var folders: deviceId.length > 0
        ? MirroredFolders.folders.filter(f => (f.devices || []).some(d => d.id === deviceId))
        : MirroredFolders.folders
    readonly property bool canMirror: MirroredFolders.devices.length > 0

    function withText(folder) {
        const names = (folder.devices || []).map(d => d.name);
        if (names.length === 0) {
            return qsTr("Not mirrored with any device");
        }
        if (names.length === 1) {
            return qsTr("With %1").arg(names[0]);
        }
        return qsTr("With %1 and %2").arg(names.slice(0, -1).join(", ")).arg(names[names.length - 1]);
    }

    function stateIcon(folder) {
        switch (folder.state) {
        case "uptodate": return "check";
        case "sending":
        case "receiving": return "swap";
        case "conflicts":
        case "error": return "warning";
        case "scanning": return "refresh";
        default: return "clock";
        }
    }

    function stateText(folder) {
        const count = (folder.conflicts || []).length;
        const step = Math.min((folder.done || 0) + 1, folder.total || 0);
        switch (folder.state) {
        case "uptodate": return qsTr("Up to date");
        case "sending": return qsTr("Sending %1 of %2 files").arg(step).arg(folder.total);
        case "receiving": return qsTr("Getting %1 of %2 files").arg(step).arg(folder.total);
        case "waiting": {
            const names = folder.waitingFor || [];
            return names.length > 1
                ? qsTr("Waiting for %1 and %2. They aren't on this network").arg(names.slice(0, -1).join(", ")).arg(names[names.length - 1])
                : qsTr("Waiting for %1. It isn't on this network").arg(names[0] || "");
        }
        case "untrusted": return qsTr("Waiting for a network marked Home");
        case "conflicts":
            return count === 1 ? qsTr("1 file was changed on both devices. Both copies were kept")
                : qsTr("%1 files were changed on both devices. Both copies were kept").arg(count);
        case "scanning": return qsTr("Checking files");
        case "error": return folder.error || qsTr("This folder can't be mirrored right now");
        default: return qsTr("Getting ready");
        }
    }

    function openMenu(button, folder) {
        folderMenu.entries = [
            { text: qsTr("Show in Files"), icon: "open-folder", run: () => MirroredFolders.showFolder(folder.path) },
            { text: qsTr("Change"), icon: "pencil", run: () => addDialog.openFor(folder) },
            { separator: true },
            { text: qsTr("Stop mirroring"), icon: "close", danger: true, run: () => {
                stopDialog.folder = folder;
                stopDialog.open();
            } }
        ];
        folderMenu.popup(button, 0, button.height + 4);
    }

    Component.onCompleted: {
        if (Navigator.request.startsWith("device:")) {
            deviceId = Navigator.request.substring(7);
            Navigator.request = "";
        }
        MirroredFolders.refresh();
    }

    Connections {
        target: MirroredFolders
        function onFailed(message) {
            errorNotice.show(qsTr("That didn't work"), message, true);
        }
    }

    Notice {
        id: errorNotice
        Layout.fillWidth: true
    }

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("A mirrored folder stays the same on each device you choose. Changes go straight between them over your own network, with nothing stored anywhere else.")
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    RowLayout {
        Layout.fillWidth: true
        visible: page.deviceId.length > 0
        spacing: 12

        UI.Label {
            Layout.fillWidth: true
            text: page.device ? qsTr("Folders mirrored with %1").arg(page.device.name) : qsTr("Folders mirrored with this device")
            color: UI.Style.inkMuted
            elide: Text.ElideRight
        }

        UI.Button {
            kind: "text"
            text: qsTr("Show all")
            onClicked: page.deviceId = ""
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: MirroredFolders.loaded && !page.canMirror && page.folders.length === 0

        UI.SettingRow {
            width: parent.width
            iconName: "link"
            title: qsTr("Link another PC first")
            description: qsTr("Mirrored folders works between PCs running Loomra OS that are linked in Linked devices. A linked PC shows up here when it's on the same network.")
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.folders.length > 0

        Column {
            width: parent.width

            Repeater {
                model: page.folders

                delegate: UI.SettingRow {
                    id: folderRow
                    required property var modelData
                    readonly property bool moving: modelData.state === "sending" || modelData.state === "receiving"

                    width: parent.width
                    iconName: "folder"
                    title: modelData.name
                    description: page.withText(modelData)

                    below: ColumnLayout {
                        width: Math.min(folderRow.width - 120, 420)
                        spacing: 6

                        RowLayout {
                            spacing: 6

                            UI.Icon {
                                name: page.stateIcon(folderRow.modelData)
                                size: 14
                                color: folderRow.modelData.state === "uptodate" ? UI.Style.accent
                                    : folderRow.modelData.state === "conflicts" || folderRow.modelData.state === "error" ? UI.Style.warning
                                    : UI.Style.inkMuted
                            }

                            UI.Label {
                                Layout.fillWidth: true
                                text: page.stateText(folderRow.modelData)
                                size: 12
                                color: UI.Style.inkMuted
                                wrapMode: Text.Wrap
                                elide: Text.ElideNone
                            }
                        }

                        UI.ProgressBar {
                            Layout.fillWidth: true
                            visible: folderRow.moving && folderRow.modelData.total > 0
                            from: 0
                            to: Math.max(1, folderRow.modelData.total)
                            value: folderRow.modelData.done || 0
                        }
                    }

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: (folderRow.modelData.conflicts || []).length > 0
                        text: qsTr("Review")
                        onClicked: conflictsDialog.openFor(folderRow.modelData.id)
                    }

                    UI.IconButton {
                        id: moreButton
                        anchors.verticalCenter: parent.verticalCenter
                        iconName: "more"
                        tip: qsTr("Options for %1").arg(folderRow.modelData.name)
                        onClicked: page.openMenu(moreButton, folderRow.modelData)
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: MirroredFolders.loaded && (page.canMirror || page.folders.length > 0)

        UI.Button {
            kind: "primary"
            text: qsTr("Add a mirrored folder")
            enabled: page.canMirror
            onClicked: addDialog.openNew(page.deviceId)
        }
    }

    UI.Menu {
        id: folderMenu
    }

    MirrorFolderDialog {
        id: addDialog
    }

    MirrorConflictsDialog {
        id: conflictsDialog
    }

    UI.Dialog {
        id: stopDialog

        property var folder: null

        title: qsTr("Stop mirroring %1?").arg(folder ? folder.name : "")
        text: qsTr("The files stay where they are on every device. Changes stop going between them.")

        buttons: [
            UI.Button {
                kind: "primary"
                text: qsTr("Stop mirroring")
                onClicked: {
                    errorNotice.hide();
                    MirroredFolders.remove(stopDialog.folder.id);
                    stopDialog.close();
                }
            },
            UI.Button {
                text: qsTr("Cancel")
                onClicked: stopDialog.close()
            }
        ]
    }
}
