import QtCore
import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import WildOS.Mail
import WildOS.UI as UI

// The message as it arrived, headers and all: where it really came from,
// which server passed it on and whether it was signed.
UI.Dialog {
    id: source

    property string key
    property string rawText
    property bool loading: false
    property bool saveFailed: false

    function ask(k) {
        key = k;
        rawText = "";
        loading = true;
        saveFailed = false;
        MailEngine.loadSource(k);
        open();
    }

    title: qsTr("Message source")
    size: "large"

    Connections {
        target: MailEngine
        function onSourceReady(k, text) {
            if (k === source.key) {
                source.rawText = text;
                source.loading = false;
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 360
        radius: UI.Style.radiusSm
        color: UI.Style.surfaceSunken
        border.width: 1
        border.color: UI.Style.borderSubtle

        UI.Spinner {
            anchors.centerIn: parent
            running: source.loading
            visible: source.loading
        }
        QQC.ScrollView {
            id: scroller
            anchors.fill: parent
            anchors.margins: 1
            visible: !source.loading
            QQC.ScrollBar.vertical: UI.ScrollBar {}
            QQC.ScrollBar.horizontal: UI.ScrollBar {}

            TextEdit {
                id: sourceText
                padding: 12
                width: scroller.availableWidth
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: source.rawText
                // The system's fixed-width face, so headers line up.
                font.family: "monospace"
                font.pixelSize: 12
                color: UI.Style.ink
                selectionColor: UI.Style.textSelection
                selectedTextColor: UI.Style.ink
                Accessible.name: qsTr("Message source")
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save message source")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "eml"
        nameFilters: [qsTr("Email messages (*.eml)"), qsTr("Text files (*.txt)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: source.saveFailed = !MailEngine.saveText(selectedFile, source.rawText)
    }
    UI.Label {
        Layout.fillWidth: true
        visible: source.saveFailed
        text: qsTr("The file couldn't be saved there. Try another folder.")
        size: 13
        color: UI.Style.danger
        wrapMode: Text.Wrap
    }

    // Close closes it, so it stays at the right-hand end, as Close does
    // on Windows.
    primaryLast: true
    buttons: [
        UI.Button {
            text: qsTr("Copy")
            enabled: !source.loading && source.rawText.length > 0
            onClicked: {
                sourceText.selectAll();
                sourceText.copy();
                sourceText.deselect();
            }
        },
        UI.Button {
            text: qsTr("Save as…")
            enabled: !source.loading && source.rawText.length > 0
            onClicked: saveDialog.open()
        },
        UI.Button {
            kind: "primary"
            text: qsTr("Close")
            onClicked: source.close()
        }
    ]
}
