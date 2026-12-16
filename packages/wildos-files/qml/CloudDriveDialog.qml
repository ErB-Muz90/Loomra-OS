import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Add a cloud drive: OneDrive, Google Drive or Dropbox, signed in to in
// the browser, then a folder in Home that every app can open, listed in the
// sidebar and This computer as File Explorer lists OneDrive. Files stay
// online until they are opened.
UI.Dialog {
    id: dialog

    property string kind: "onedrive"
    // "choose", "signin" (waiting for the browser) or "connecting".
    property string step: "choose"
    property url signInUrl
    property string problem

    signal added(url folder)

    title: qsTr("Add a cloud drive")
    text: step === "choose" ? qsTr("Your files show in a folder in Home and stay online until you open them.")
        : step === "signin" ? qsTr("Sign in and allow access in your browser, then come back here.")
        : qsTr("Connecting your drive…")

    function show() {
        kind = "onedrive";
        step = "choose";
        signInUrl = "";
        problem = "";
        open();
        oneDrive.checked = true;
        oneDrive.forceActiveFocus();
    }

    function start() {
        if (step !== "choose" || !CloudDrives.canAdd()) {
            return;
        }
        problem = "";
        signInUrl = "";
        step = "signin";
        CloudDrives.add(kind);
    }

    onClosed: {
        if (step !== "choose") {
            CloudDrives.cancelAdd();
            step = "choose";
        }
    }

    Connections {
        target: CloudDrives
        enabled: dialog.visible
        function onAddProgress(step, url, message, folder) {
            if (step === "browser") {
                dialog.signInUrl = url;
            } else if (step === "connecting") {
                dialog.step = "connecting";
            } else if (step === "done") {
                dialog.step = "choose";
                dialog.close();
                dialog.added(folder);
            } else if (step === "failed") {
                dialog.step = "choose";
                dialog.problem = message;
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: dialog.step === "choose"
        spacing: 8

        UI.ChoiceCard {
            id: oneDrive
            Layout.fillWidth: true
            title: "OneDrive"
            description: qsTr("A Microsoft account, personal or from work or school")
            checked: dialog.kind === "onedrive"
            onClicked: dialog.kind = "onedrive"
        }

        UI.ChoiceCard {
            Layout.fillWidth: true
            title: "Google Drive"
            description: qsTr("A Google account")
            checked: dialog.kind === "drive"
            onClicked: dialog.kind = "drive"
        }

        UI.ChoiceCard {
            Layout.fillWidth: true
            title: "Dropbox"
            description: qsTr("A Dropbox account")
            checked: dialog.kind === "dropbox"
            onClicked: dialog.kind = "dropbox"
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: dialog.step !== "choose"
        spacing: 10

        UI.Spinner {
            Layout.alignment: Qt.AlignTop
        }

        UI.Label {
            Layout.fillWidth: true
            text: dialog.step === "signin" ? qsTr("Waiting for you to sign in…") : qsTr("Opening %1…").arg(dialog.kind === "onedrive" ? "OneDrive" : dialog.kind === "drive" ? "Google Drive" : "Dropbox")
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    UI.Label {
        Layout.fillWidth: true
        visible: dialog.step === "signin" && dialog.signInUrl.toString().length > 0
        text: qsTr("If your browser didn't open, open this page in it: %1").arg(dialog.signInUrl.toString())
        font.pixelSize: UI.Style.px(12)
        color: UI.Style.inkMuted
        textFormat: Text.PlainText
        wrapMode: Text.WrapAnywhere
        elide: Text.ElideNone
    }

    UI.Label {
        Layout.fillWidth: true
        visible: dialog.step === "choose" && (dialog.problem.length > 0 || !CloudDrives.canAdd())
        text: dialog.problem.length > 0 ? dialog.problem : qsTr("Cloud drives need rclone, which is not installed on this PC.")
        font.pixelSize: UI.Style.px(12)
        color: UI.Style.danger
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    buttons: [
        UI.Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        UI.Button {
            kind: "primary"
            text: qsTr("Sign in")
            visible: dialog.step === "choose"
            enabled: CloudDrives.canAdd()
            onClicked: dialog.start()
        },
        UI.Button {
            text: qsTr("Open sign-in page")
            visible: dialog.step === "signin" && dialog.signInUrl.toString().length > 0
            onClicked: Qt.openUrlExternally(dialog.signInUrl)
        }
    ]
}
