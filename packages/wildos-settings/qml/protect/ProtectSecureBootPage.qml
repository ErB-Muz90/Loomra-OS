pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// P04 Turn on Secure Boot. Loomra OS starts from Debian's signed start-up
// files, so the only part left is the switch in the firmware, which PC
// makers keep in the firmware's own screen. Restart into firmware goes
// straight there; the level chosen is remembered so Your plan is waiting
// when the set-up is opened again.
ProtectPage {
    id: page

    readonly property var fw: wizard.pc.firmware || {}
    readonly property bool uefi: (wizard.pc.secure_boot || {}).uefi === true
    readonly property bool on: wizard.secureBootOn
    readonly property bool nvidia: (wizard.pc.nvidia || {}).present === true
    readonly property string vendorKey: vendorOf(String(fw.sys_vendor || ""))
    property bool confirmRestart: false
    property string error

    // Where each maker keeps the switch, as their own manuals name it.
    readonly property var places: [
        { key: "dell", name: "Dell", where: qsTr("Boot Configuration > Secure Boot") },
        { key: "lenovo", name: "Lenovo", where: qsTr("Security > Secure Boot") },
        { key: "hp", name: "HP", where: qsTr("Advanced > Secure Boot Configuration") },
        { key: "asus", name: "ASUS", where: qsTr("Boot > Secure Boot") },
        { key: "acer", name: "Acer", where: qsTr("Boot > Secure Boot (set a supervisor password first)") },
        { key: "msi", name: "MSI", where: qsTr("Settings > Security > Secure Boot") },
        { key: "framework", name: "Framework", where: qsTr("Security > Secure Boot") }
    ]
    readonly property var place: places.find(p => p.key === vendorKey) || null

    heading: qsTr("Turn on Secure Boot")
    intro: qsTr("Makes sure only Loomra OS's own start-up files can run, so nobody can quietly swap them while you're away.")
    skipStep: on ? "" : "secure-boot"
    primaryText: on || !uefi ? qsTr("Continue") : qsTr("I've switched it on")
    primaryBusy: checking.running
    footerNote: error
    footerNoteWarning: true

    onPrimaryClicked: {
        if (on) {
            wizard.mark("secure-boot", "done");
            wizard.next();
        } else if (!uefi) {
            wizard.skip("secure-boot");
        } else {
            ProtectPC.refresh();
            checking.start();
        }
    }

    // Check answers asynchronously; give it a moment before saying it's off.
    Timer {
        id: checking
        interval: 1500
        onTriggered: {
            if (page.wizard.secureBootOn) {
                page.error = "";
                page.wizard.mark("secure-boot", "done");
                page.wizard.next();
            } else {
                page.error = qsTr("Secure Boot still reads as off. Restart into the firmware and switch it on, or skip this step.");
            }
        }
    }

    Connections {
        target: ProtectPC
        function onStepFailed(step, message) {
            if (step === "firmware-setup") {
                page.confirmRestart = false;
                page.error = message;
            }
        }
    }

    function vendorOf(vendor) {
        const v = vendor.toLowerCase();
        if (v.indexOf("dell") >= 0) return "dell";
        if (v.indexOf("lenovo") >= 0) return "lenovo";
        if (v.indexOf("hewlett") >= 0 || v === "hp" || v.startsWith("hp ")) return "hp";
        if (v.indexOf("asus") >= 0) return "asus";
        if (v.indexOf("acer") >= 0) return "acer";
        if (v.indexOf("micro-star") >= 0 || v.indexOf("msi") >= 0) return "msi";
        if (v.indexOf("framework") >= 0) return "framework";
        return "";
    }

    function pcName() {
        const product = String(fw.product_name || "");
        const known = place ? place.name : "";
        if (product.length === 0 || product === "unknown") {
            return known;
        }
        return known.length > 0 && product.toLowerCase().indexOf(known.toLowerCase()) < 0 ? known + " " + product : product;
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 18

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 11
            Layout.alignment: Qt.AlignTop
            spacing: 14

            ProtectCard {
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    ProtectCaption {
                        Layout.bottomMargin: 8
                        text: qsTr("Done for you")
                    }

                    ProtectCheckLine {
                        Layout.fillWidth: true
                        text: qsTr("Loomra OS start-up files are signed")
                        kind: "ready"
                        statusText: qsTr("Done")
                    }

                    // NVIDIA's own driver is built on this PC, so Secure Boot
                    // only loads it once Loomra OS's key is in the firmware.
                    ProtectCheckLine {
                        visible: page.nvidia
                        Layout.fillWidth: true
                        text: qsTr("Loomra OS key added to this PC's firmware list")
                        kind: "todo"
                        statusText: qsTr("To do")
                    }

                    ProtectCheckLine {
                        Layout.fillWidth: true
                        text: qsTr("Switch Secure Boot on in the firmware")
                        kind: page.on ? "ready" : page.uefi ? "todo" : "problem"
                        statusText: page.on ? qsTr("Done") : page.uefi ? qsTr("Your turn") : qsTr("Not available")
                    }
                }
            }

            ProtectCard {
                visible: !page.on
                Layout.fillWidth: true

                RowLayout {
                    width: parent.width
                    spacing: 14

                    ProtectTile {
                        Layout.alignment: Qt.AlignTop
                        iconName: page.uefi ? "restart" : "warning"
                        tint: UI.Style.warning
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        UI.Label {
                            Layout.fillWidth: true
                            text: page.uefi ? qsTr("One thing we can't do from here") : qsTr("This PC can't use Secure Boot")
                            size: 14
                            font.weight: UI.Style.weightSemiBold
                        }

                        UI.Label {
                            Layout.fillWidth: true
                            textFormat: Text.StyledText
                            text: page.uefi ? page.howTo() : qsTr("It started the old way (legacy BIOS), which has no Secure Boot. Skip this step; everything else still works.")
                            size: 13
                            lineHeight: 1.4
                            wrapMode: Text.Wrap
                            color: UI.Style.inkMuted
                        }

                        UI.Label {
                            visible: page.confirmRestart
                            Layout.fillWidth: true
                            text: qsTr("This PC restarts straight away. Save anything open first.")
                            size: 13
                            wrapMode: Text.Wrap
                            color: UI.Style.warning
                        }

                        RowLayout {
                            visible: page.uefi
                            Layout.topMargin: 4
                            spacing: 8

                            UI.Button {
                                kind: "primary"
                                iconName: "restart"
                                text: page.confirmRestart ? qsTr("Restart now") : qsTr("Restart into firmware")
                                busy: ProtectPC.busy
                                onClicked: {
                                    if (!page.confirmRestart) {
                                        page.confirmRestart = true;
                                        return;
                                    }
                                    page.error = "";
                                    page.wizard.rememberForRestart();
                                    ProtectPC.apply("firmware-setup", {});
                                }
                            }

                            UI.Button {
                                visible: page.confirmRestart
                                text: qsTr("Cancel")
                                onClicked: page.confirmRestart = false
                            }
                        }
                    }
                }
            }

            ProtectCard {
                visible: !page.on && page.uefi
                Layout.fillWidth: true

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    ProtectCaption {
                        Layout.bottomMargin: 6
                        text: qsTr("Where to find it")
                    }

                    Repeater {
                        model: page.places

                        ProtectFact {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            rowHeight: 30
                            label: modelData.name
                            value: modelData.where
                            rule: index < page.places.length - 1
                        }
                    }
                }
            }
        }

        ProtectInfoPanel {
            Layout.fillWidth: true
            Layout.preferredWidth: 10
            Layout.alignment: Qt.AlignTop
            protects: [
                qsTr("Someone changing the start-up files while the PC is out of your sight, so the next time you type your password, they get a copy of it"),
                qsTr("Malware that hides below Loomra OS and loads before it")
            ]
            how: qsTr("When the PC starts, the firmware checks every start-up file carries a trusted signature before running it. A changed file has no valid signature, so it never runs. It also lets the security chip check start-up later in this set-up.")
            limit: qsTr("Rare and targeted, but it's the one attack that beats a strong password. Without Secure Boot, the TPM step later is not offered.")
        }
    }

    function howTo() {
        const strong = s => "<span style=\"color:" + UI.Style.ink + "\">" + s + "</span>";
        const intro = qsTr("PC makers only let you switch Secure Boot on in the firmware screen. We'll restart straight into it.");
        const name = pcName();
        let where;
        if (place && name.length > 0) {
            where = qsTr("On this PC (%1) it's under %2.").arg(name).arg(strong(place.where));
        } else if (place) {
            where = qsTr("On this PC it's under %1.").arg(strong(place.where));
        } else {
            where = qsTr("It's usually under Security or Boot, and called Secure Boot. Some PCs need a firmware password set before it can be changed.");
        }
        return intro + " " + where + " " + qsTr("Switch it on, choose Save and Exit, then open Protect this PC again to carry on.");
    }
}
