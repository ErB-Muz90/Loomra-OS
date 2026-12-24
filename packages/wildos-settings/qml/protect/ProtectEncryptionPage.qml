pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// P05 Disk encryption: what the installer set up, read from the disk's
// own header. A disk that isn't encrypted is said plainly; encrypting one
// in place is not something this set-up can do yet.
ProtectPage {
    id: page

    readonly property var disk: wizard.pc.disk || {}
    readonly property var memory: wizard.pc.memory || {}
    readonly property string kdf: wizard.kdfName()

    heading: qsTr("Disk encryption")
    intro: wizard.encrypted ? qsTr("The foundation everything else builds on. Your disk was encrypted when Loomra OS was installed.")
                            : qsTr("The foundation everything else builds on. This PC's disk isn't encrypted.")

    onPrimaryClicked: {
        if (wizard.encrypted) {
            wizard.mark("encryption", "done");
        }
        wizard.next();
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 18

        ProtectCard {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop

            ColumnLayout {
                width: parent.width
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 10
                    spacing: 14

                    ProtectTile {
                        tileSize: 40
                        iconSize: 20
                        iconName: "hard-drive"
                        tint: page.wizard.encrypted ? UI.Style.success : UI.Style.warning
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        UI.Label {
                            text: page.wizard.encrypted ? qsTr("Already on") : qsTr("Not encrypted")
                            size: 16
                            font.weight: UI.Style.weightSemiBold
                        }

                        UI.Label {
                            Layout.fillWidth: true
                            text: page.wizard.encrypted ? qsTr("Nothing to do here") : qsTr("Encrypting a disk in place isn't available yet")
                            size: 13
                            wrapMode: Text.Wrap
                            color: UI.Style.inkMuted
                        }
                    }
                }

                UI.Label {
                    visible: !page.wizard.encrypted
                    Layout.fillWidth: true
                    text: qsTr("Anyone who takes this PC can read what's on it. The steps that follow still help while it's on, and reinstalling Loomra OS with encryption switched on protects it fully.")
                    size: 13
                    lineHeight: 1.4
                    wrapMode: Text.Wrap
                    color: UI.Style.inkMuted
                }

                ProtectFact {
                    visible: page.wizard.encrypted
                    Layout.fillWidth: true
                    label: qsTr("Status")
                    value: qsTr("On, for Loomra OS and everything you save")
                }

                ProtectFact {
                    visible: page.wizard.encrypted
                    Layout.fillWidth: true
                    label: qsTr("Cipher")
                    value: page.wizard.cipherName()
                }

                ProtectFact {
                    visible: page.wizard.encrypted && page.kdf.length > 0
                    Layout.fillWidth: true
                    label: qsTr("Password to key")
                    value: page.kdf.startsWith("Argon2") ? qsTr("%1, slow and memory-hard").arg(page.kdf) : page.kdf
                }

                ProtectFact {
                    visible: page.wizard.encrypted
                    Layout.fillWidth: true
                    label: page.wizard.canHibernate ? qsTr("Swap and hibernate") : qsTr("Swap")
                    value: (page.memory.disk_swap_mib || 0) > 0 ? qsTr("Inside the encrypted disk") : qsTr("In memory only, never written to disk")
                }
            }
        }

        ProtectInfoPanel {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop
            protects: [
                qsTr("A thief who takes the PC while it's switched off and reads the disk in another computer"),
                qsTr("Someone pulling the drive out to copy your files"),
                qsTr("Selling or recycling the PC without wiping it")
            ]
            how: qsTr("Every file is scrambled with a key that only your unlock method can open. Without it, the disk is random noise. There is no known shortcut for AES-256, including with quantum computers.")
            limit: qsTr("Encryption protects a PC that is cold. Asleep or locked, the key is still in memory, which is what Lockdown and cold sleep fix later.")
        }
    }
}
