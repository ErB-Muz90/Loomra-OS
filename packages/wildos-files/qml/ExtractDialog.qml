import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Extract to, as File Explorer's Extract Compressed (Zipped) Folders: the
// folder the files go to, a Browse button and Show extracted files when
// complete. Files does the extracting itself, so it works without the
// Archive app.
UI.Dialog {
    id: dialog

    property url archive
    property var hostWindow: null
    property bool tried: false
    property bool showAfter: true
    readonly property var check: FileOps.checkExtractDestination(archive, folderBox.text)

    title: qsTr("Extract to")
    text: qsTr("Files will be extracted to this folder.")

    function show(target) {
        archive = target;
        folderBox.text = FileOps.extractDestination(target);
        tried = false;
        open();
        folderBox.forceActiveFocus();
        folderBox.selectAll();
    }

    function extract() {
        tried = true;
        if (!check.ok) {
            folderBox.forceActiveFocus();
            return;
        }
        close();
        FileOps.extractAll(archive, folderBox.text, showAfter);
    }

    Connections {
        target: FileOps
        enabled: dialog.visible
        // A folder picked with Browse gets the archive's own folder inside
        // it, as the suggestion has, so Hello.zip extracted into Documents
        // lands in Documents/Hello rather than loose in Documents.
        function onExtractFolderChosen(path) {
            const suggested = FileOps.extractDestination(dialog.archive);
            const name = suggested.substring(suggested.lastIndexOf("/") + 1);
            folderBox.text = path.replace(/\/+$/, "") + "/" + name;
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        UI.TextField {
            id: folderBox
            Layout.fillWidth: true
            Accessible.name: qsTr("Folder")
            error: dialog.tried && !dialog.check.ok
            Keys.onReturnPressed: dialog.extract()
            Keys.onEnterPressed: dialog.extract()
        }

        UI.Button {
            text: qsTr("Browse…")
            onClicked: FileOps.chooseExtractFolder(dialog.hostWindow, folderBox.text)
        }
    }

    UI.Label {
        Layout.fillWidth: true
        visible: dialog.tried && !dialog.check.ok
        text: dialog.check.error ?? ""
        font.pixelSize: UI.Style.px(12)
        color: UI.Style.danger
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    UI.CheckBox {
        Layout.topMargin: 4
        text: qsTr("Show extracted files when complete")
        checked: dialog.showAfter
        onToggled: dialog.showAfter = checked
    }

    buttons: [
        UI.Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        UI.Button {
            kind: "primary"
            text: qsTr("Extract")
            enabled: folderBox.text.trim().length > 0
            onClicked: dialog.extract()
        }
    ]
}
