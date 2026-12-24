pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// P14 Just a home PC: what turning disk encryption off keeps and what it
// gives up, side by side, and a box to tick before the button works. On a
// disk that isn't encrypted there is nothing to turn off.
ProtectPage {
    id: page

    property bool understood: false
    property bool working: false
    property bool started: false
    property string message
    property string error
    // Decrypting the disk the PC runs from waits on power-cut tests (the
    // service refuses it until then), so neither the button nor the box to
    // tick before it is shown.
    readonly property bool canDecrypt: false

    eyebrow: qsTr("Just a home PC")
    heading: qsTr("Just a home PC: are you sure?")
    intro: qsTr("That's a fair choice for a desktop that never leaves the house. Here's exactly what changes, so it's a decision and not a surprise.")
    primaryText: page.wizard.encrypted && !started ? qsTr("Keep encryption on") : qsTr("Done")
    footerNote: error.length > 0 ? error : working ? message : ""
    footerNoteWarning: error.length > 0

    onPrimaryClicked: {
        if (page.wizard.encrypted && !started) {
            page.wizard.choice = "everyday";
            page.wizard.go("needs");
        } else {
            page.wizard.close();
        }
    }

    extraButtons: UI.Button {
        visible: page.canDecrypt && page.wizard.encrypted && !page.started
        danger: true
        text: qsTr("Turn encryption off")
        enabled: page.understood && !page.working
        busy: page.working
        onClicked: {
            page.error = "";
            page.working = true;
            ProtectPC.apply("decrypt", {});
        }
    }

    Connections {
        target: ProtectPC

        function onStepProgress(step, fraction, text) {
            if (step === "decrypt") {
                page.message = text;
            }
        }
        function onStepDone(step, result) {
            if (step === "decrypt") {
                page.working = false;
                page.started = true;
            }
        }
        function onStepFailed(step, text) {
            if (step === "decrypt") {
                page.working = false;
                page.error = text;
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 16

        ProtectCard {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.fillHeight: true

            ColumnLayout {
                width: parent.width
                spacing: 12

                UI.Label {
                    text: qsTr("You keep")
                    size: 14
                    font.weight: UI.Style.weightSemiBold
                }

                Repeater {
                    model: [qsTr("Lock screen, password and fingerprint sign-in"), qsTr("Panic key, firewall and everything else in Loomra OS")]
                        .concat(page.canDecrypt ? [qsTr("Starts straight to the desktop, no disk password")] : [])

                    RowLayout {
                        id: kept
                        required property string modelData
                        Layout.fillWidth: true
                        spacing: 10

                        PathIcon {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 2
                            name: "check"
                            size: 15
                            color: UI.Style.success
                        }

                        UI.Label {
                            Layout.fillWidth: true
                            text: kept.modelData
                            size: 13
                            lineHeight: 1.3
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }

        ProtectCard {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            border.color: Qt.alpha(UI.Style.danger, 0.25)

            ColumnLayout {
                width: parent.width
                spacing: 12

                UI.Label {
                    text: qsTr("You give up")
                    size: 14
                    font.weight: UI.Style.weightSemiBold
                }

                Repeater {
                    model: [qsTr("Anyone who takes the PC can read every file on it by plugging the drive into another computer"),
                        qsTr("Saved passwords in your browser and app sign-ins can be lifted the same way"),
                        qsTr("Selling or recycling the PC means wiping it properly first")]

                    RowLayout {
                        id: lost
                        required property string modelData
                        Layout.fillWidth: true
                        spacing: 10

                        PathIcon {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 2
                            name: "close"
                            size: 15
                            color: UI.Style.danger
                        }

                        UI.Label {
                            Layout.fillWidth: true
                            text: lost.modelData
                            size: 13
                            lineHeight: 1.3
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }

    ProtectCard {
        Layout.fillWidth: true

        RowLayout {
            width: parent.width
            spacing: 14

            ProtectTile {
                iconName: page.started ? "check" : "info"
                tint: page.started ? UI.Style.success : UI.Style.accent
            }

            UI.Label {
                Layout.fillWidth: true
                textFormat: Text.StyledText
                text: page.note()
                size: 13
                lineHeight: 1.4
                wrapMode: Text.Wrap
                color: UI.Style.inkMuted
            }
        }
    }

    Rectangle {
        visible: page.canDecrypt && page.wizard.encrypted && !page.started
        Layout.fillWidth: true
        implicitHeight: Math.max(44, understoodBox.implicitHeight + 12)
        radius: 8
        color: UI.Style.surfaceRaised
        border.width: 1
        border.color: UI.Style.borderSubtle

        UI.CheckBox {
            id: understoodBox
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("I understand anyone with this PC in their hands could read my files")
            checked: page.understood
            enabled: !page.working
            onToggled: page.understood = checked
        }
    }

    function note() {
        const strong = s => "<span style=\"color:" + UI.Style.ink + "\">" + s + "</span>";
        if (!wizard.encrypted) {
            return strong(qsTr("This PC's disk isn't encrypted,")) + " " + qsTr("so there's nothing to turn off. The lock screen, panic key and firewall stay as they are.");
        }
        if (!canDecrypt) {
            return strong(qsTr("Turning encryption off isn't available yet.")) + " " + qsTr("Until it is, the disk stays encrypted. Day to day that costs nothing but typing your password at start-up.");
        }
        if (started) {
            return strong(qsTr("Turning encryption off has started.")) + " " + qsTr("It runs in the background, and you can keep using the PC while it does.");
        }
        return strong(qsTr("Turning encryption off takes a while")) + " " + qsTr("and runs in the background. Turning it back on later means encrypting the disk in place, which this set-up can't do yet.");
    }
}
