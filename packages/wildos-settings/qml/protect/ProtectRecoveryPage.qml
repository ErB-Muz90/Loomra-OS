pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// P09 Recovery. The installer made the recovery key and showed it once;
// it is kept nowhere on this PC, so this step checks the person's copy
// still opens the disk. A key that was lost or seen by someone else can
// be replaced: the new one is shown here once, can be printed or shown as
// a QR code, and is never copied to the clipboard or saved. Leaving the
// page destroys it, and the key with it.
ProtectPage {
    id: page

    readonly property string keyAlphabet: "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
    property string checkResult: ""
    property bool checking: false
    property bool making: false
    property bool askUnlock: false
    property string newKey
    property bool showQr: false
    property string error
    readonly property bool checkedOk: checkResult === "ok"
    readonly property var groups: newKey.length > 0 ? newKey.split("-") : []
    readonly property bool groupsMatch: groups.length === 6 && clean(group3.text) === groups[2] && clean(group6.text) === groups[5]
    readonly property bool hasKey: page.wizard.has("yubikey")

    heading: qsTr("Check you still have your recovery key")
    intro: qsTr("The way back in if everything else is lost. Loomra OS made it when it was installed and showed it once. It isn't kept anywhere on this PC, so only your copy counts.")
    skipStep: checkedOk || newKey.length > 0 ? "" : "recovery"
    primaryText: newKey.length > 0 ? qsTr("I've saved it") : qsTr("Continue")
    primaryEnabled: newKey.length > 0 ? groupsMatch : checkedOk
    footerNote: error
    footerNoteWarning: true

    onPrimaryClicked: {
        page.wizard.mark("recovery", "done");
        forget();
        page.wizard.next();
    }

    Component.onDestruction: newKey = ""

    function forget() {
        newKey = "";
        keyField.text = "";
        group3.text = "";
        group6.text = "";
        unlockField.text = "";
        showQr = false;
    }

    // Capitals only from the key's alphabet; lower case, spaces and missing
    // dashes are all fine to type.
    function clean(value) {
        let out = "";
        const upper = String(value).toUpperCase();
        for (let i = 0; i < upper.length; i++) {
            if (keyAlphabet.indexOf(upper[i]) >= 0) {
                out += upper[i];
            }
        }
        return out;
    }

    function grouped(value) {
        const c = clean(value).slice(0, 30);
        const parts = [];
        for (let i = 0; i < c.length; i += 5) {
            parts.push(c.slice(i, i + 5));
        }
        return parts.join("-");
    }

    Connections {
        target: ProtectPC

        function onStepDone(step, result) {
            if (step === "check-recovery") {
                page.checking = false;
                page.checkResult = result.ok === true ? "ok" : "wrong";
            } else if (step === "new-recovery") {
                page.making = false;
                page.askUnlock = false;
                unlockField.text = "";
                page.newKey = result.key || "";
                page.wizard.newRecoveryKey = page.newKey.length > 0;
            }
        }
        function onStepFailed(step, message) {
            if (step === "check-recovery") {
                page.checking = false;
                page.error = message;
            } else if (step === "new-recovery") {
                page.making = false;
                page.error = message;
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 22

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 11
            Layout.alignment: Qt.AlignTop
            spacing: 14

            ProtectCard {
                visible: page.newKey.length === 0
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    UI.Label {
                        text: qsTr("Type your recovery key")
                        size: 14
                        font.weight: UI.Style.weightSemiBold
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        Layout.bottomMargin: 12
                        text: qsTr("Six groups of five letters and numbers, from your copy. Capitals and dashes are added for you.")
                        size: 13
                        wrapMode: Text.Wrap
                        color: UI.Style.inkMuted
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        UI.TextField {
                            id: keyField
                            Layout.fillWidth: true
                            size: "large"
                            font.family: "monospace"
                            placeholderText: qsTr("XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX")
                            accessibleName: qsTr("Recovery key")
                            enabled: !page.checking
                            error: page.checkResult === "wrong"
                            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhPreferUppercase
                            onTextEdited: {
                                const formatted = page.grouped(text);
                                if (formatted !== text) {
                                    text = formatted;
                                    cursorPosition = text.length;
                                }
                                page.checkResult = "";
                            }
                            onAccepted: checkButton.clicked()
                        }

                        UI.Button {
                            id: checkButton
                            text: qsTr("Check")
                            busy: page.checking
                            enabled: page.clean(keyField.text).length === 30 && !page.checking
                            onClicked: {
                                if (!enabled) {
                                    return;
                                }
                                page.error = "";
                                page.checking = true;
                                ProtectPC.apply("check-recovery", { key: page.grouped(keyField.text) });
                            }
                        }
                    }

                    RowLayout {
                        visible: page.checkResult.length > 0
                        Layout.fillWidth: true
                        Layout.topMargin: 12
                        spacing: 8

                        PathIcon {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 1
                            name: page.checkedOk ? "check" : "warning"
                            size: 15
                            color: page.checkedOk ? UI.Style.success : UI.Style.warning
                        }

                        UI.Label {
                            Layout.fillWidth: true
                            text: page.checkedOk ? qsTr("That key opens the disk. Keep your copy where it is.")
                                                 : qsTr("That key doesn't open the disk. Check each group against your copy, or make a new key below.")
                            size: 13
                            wrapMode: Text.Wrap
                            color: page.checkedOk ? UI.Style.success : UI.Style.warning
                        }
                    }
                }
            }

            ProtectCard {
                visible: page.newKey.length === 0
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        // Preferred width 0: the wrapped text takes only what the
                        // button leaves, instead of its one-line width pushing the
                        // button past the card's edge.
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0
                            spacing: 2

                            UI.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: qsTr("Lost it, or has someone else seen it?")
                                size: 14
                                font.weight: UI.Style.weightSemiBold
                            }

                            UI.Label {
                                Layout.fillWidth: true
                                text: qsTr("Make a new one. The old key stops working once the new one has opened the disk.")
                                size: 13
                                wrapMode: Text.Wrap
                                color: UI.Style.inkMuted
                            }
                        }

                        UI.Button {
                            Layout.alignment: Qt.AlignVCenter
                            visible: !page.askUnlock
                            text: qsTr("Make a new recovery key")
                            onClicked: page.askUnlock = true
                        }
                    }

                    ColumnLayout {
                        visible: page.askUnlock
                        Layout.fillWidth: true
                        Layout.topMargin: 14
                        spacing: 10

                        ProtectUnlockField {
                            id: unlockField
                            Layout.fillWidth: true
                            label: qsTr("Your disk password or current recovery key")
                            hint: qsTr("Needed to add the new key to the disk")
                            enabled: !page.making
                            onAccepted: makeButton.clicked()
                        }

                        RowLayout {
                            spacing: 8

                            UI.Button {
                                id: makeButton
                                kind: "primary"
                                text: qsTr("Make key")
                                busy: page.making
                                enabled: unlockField.text.length > 0 && !page.making
                                onClicked: {
                                    if (!enabled) {
                                        return;
                                    }
                                    page.error = "";
                                    page.making = true;
                                    ProtectPC.apply("new-recovery", { unlock: unlockField.text });
                                }
                            }

                            UI.Button {
                                text: qsTr("Cancel")
                                enabled: !page.making
                                onClicked: {
                                    unlockField.text = "";
                                    page.askUnlock = false;
                                }
                            }
                        }
                    }
                }
            }

            ProtectCard {
                visible: page.newKey.length > 0
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true

                        UI.Label {
                            Layout.fillWidth: true
                            text: qsTr("Your new recovery key")
                            size: 14
                            font.weight: UI.Style.weightSemiBold
                        }

                        UI.Button {
                            size: "small"
                            iconName: "printer"
                            text: qsTr("Print")
                            onClicked: ProtectPrint.print(qsTr("Loomra OS recovery key"), page.printLines(), page.newKey, qrCode.rows)
                        }

                        UI.Button {
                            size: "small"
                            text: page.showQr ? qsTr("Hide QR") : qsTr("Show as QR")
                            onClicked: page.showQr = !page.showQr
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        GridLayout {
                            Layout.fillWidth: true
                            // Beside the QR code three across leaves each group
                            // too narrow to read; two across keeps them clear.
                            columns: page.showQr ? 2 : 3
                            rowSpacing: 8
                            columnSpacing: 8

                            Repeater {
                                model: page.groups

                                Rectangle {
                                    id: groupBox
                                    required property int index
                                    required property string modelData
                                    Layout.fillWidth: true
                                    implicitHeight: 44
                                    radius: 8
                                    color: UI.Style.dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(0, 0, 0, 0.04)
                                    border.width: 1
                                    border.color: UI.Style.borderSubtle

                                    Row {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 14
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 10

                                        UI.Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: groupBox.index + 1
                                            size: 12
                                            color: UI.Style.inkSubtle
                                        }

                                        UI.Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: groupBox.modelData
                                            size: 18
                                            font.family: "monospace"
                                            font.letterSpacing: 1
                                        }
                                    }
                                }
                            }
                        }

                        ProtectQrCode {
                            id: qrCode
                            visible: page.showQr
                            Layout.preferredWidth: 152
                            Layout.preferredHeight: 152
                            text: page.newKey
                        }
                    }
                }
            }

            ProtectCard {
                visible: page.newKey.length > 0
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    UI.Label {
                        text: qsTr("Check you have it")
                        size: 14
                        font.weight: UI.Style.weightSemiBold
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        Layout.bottomMargin: 12
                        text: qsTr("Type groups 3 and 6 from your copy, not from the screen.")
                        size: 13
                        wrapMode: Text.Wrap
                        color: UI.Style.inkMuted
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        UI.TextField {
                            id: group3
                            Layout.fillWidth: true
                            font.family: "monospace"
                            placeholderText: qsTr("Group 3")
                            maximumLength: 5
                            textMenu: false
                            error: page.clean(text).length === 5 && page.groups.length === 6 && page.clean(text) !== page.groups[2]
                            onTextEdited: text = page.clean(text)
                        }

                        UI.TextField {
                            id: group6
                            Layout.fillWidth: true
                            font.family: "monospace"
                            placeholderText: qsTr("Group 6")
                            maximumLength: 5
                            textMenu: false
                            error: page.clean(text).length === 5 && page.groups.length === 6 && page.clean(text) !== page.groups[5]
                            onTextEdited: text = page.clean(text)
                        }
                    }
                }
            }
        }

        ProtectInfoPanel {
            Layout.fillWidth: true
            Layout.preferredWidth: 10
            Layout.alignment: Qt.AlignTop
            protects: page.hasKey
                ? [qsTr("Losing your YubiKey and forgetting your PIN"), qsTr("A motherboard repair that wipes the security chip"), qsTr("Being locked out after too many wrong PINs")]
                : page.wizard.has("tpm-pin")
                ? [qsTr("Forgetting your PIN and your password"), qsTr("A motherboard repair that wipes the security chip"), qsTr("Being locked out after too many wrong PINs")]
                : [qsTr("Forgetting your disk password")]
            how: qsTr("30 characters, 150 random bits, too many combinations to guess, quantum computers included. It opens the disk on its own. It's made on this PC, shown once, and never sent anywhere.")
            limit: page.hasKey
                ? qsTr("Anyone who finds it can open your disk. Write it down and keep it away from the PC, ideally in two places. If you lose it and your key, nobody can get your files back, us included.")
                : qsTr("Anyone who finds it can open your disk. Write it down and keep it away from the PC, ideally in two places. If you lose it and forget your password, nobody can get your files back, us included.")
        }
    }

    function printLines() {
        const fw = page.wizard.pc.firmware || {};
        const product = String(fw.product_name || "");
        const lines = [];
        if (product.length > 0 && product !== "unknown") {
            lines.push(qsTr("For: %1").arg(product));
        }
        lines.push(qsTr("Made on %1.").arg(Format.longDate(new Date())));
        lines.push(qsTr("This key opens the encrypted disk on its own. Keep it away from the PC, ideally in two places, and don't photograph it."));
        return lines;
    }
}
