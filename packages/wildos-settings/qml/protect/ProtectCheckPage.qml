pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// P02 Check this PC: what wildos-protectd's Check found, one row each.
// Green is in place already, blue is something this set-up takes care of,
// amber is a problem worth knowing about before going on.
ProtectPage {
    id: page

    readonly property var pc: wizard.pc
    readonly property var rows: makeRows(pc)
    readonly property int checkSeconds: Math.max(1, Math.round(pc.seconds || 0))

    heading: qsTr("Here is where this PC stands")
    intro: qsTr("We looked at the hardware and settings that decide how well your files are protected. Green is already done. Blue is something this set-up will take care of.")

    onPrimaryClicked: wizard.next()

    Component.onCompleted: ProtectPC.refresh()

    function makeRows(s) {
        const out = [];
        if (s.disk === undefined) {
            return out;
        }
        if (s.disk.encrypted) {
            const kdf = wizard.kdfName();
            out.push({ icon: "hard-drive", title: qsTr("Disk encryption"), kind: "ready", status: qsTr("Ready"),
                       sub: kdf.startsWith("Argon2")
                            ? qsTr("On. %1 with a slow, memory-hard password key").arg(wizard.cipherName())
                            : qsTr("On. %1").arg(wizard.cipherName()) });
        } else {
            out.push({ icon: "hard-drive", title: qsTr("Disk encryption"), kind: "problem", status: qsTr("Off"),
                       sub: qsTr("Off. Anyone who takes this PC can read what's on it") });
        }

        const tpm = s.tpm || {};
        if (tpm.present && tpm.usable !== false) {
            out.push({ icon: "chip", title: qsTr("Security chip (TPM 2.0)"), kind: "ready", status: qsTr("Ready"),
                       sub: tpm.maker && tpm.maker !== "unknown" ? qsTr("Found, made by %1, ready to use").arg(tpm.maker) : qsTr("Found, ready to use") });
        } else if (tpm.present) {
            out.push({ icon: "chip", title: qsTr("Security chip (TPM 2.0)"), kind: "problem", status: qsTr("Not ready"),
                       sub: qsTr("Found, but it isn't ready to use. It may be switched off in the firmware") });
        } else {
            out.push({ icon: "chip", title: qsTr("Security chip (TPM 2.0)"), kind: "off", status: qsTr("Not found"),
                       sub: qsTr("Not found, so TPM plus PIN isn't offered") });
        }

        const sb = s.secure_boot || {};
        if (sb.enabled) {
            out.push({ icon: "monitor", title: qsTr("Secure Boot"), kind: "ready", status: qsTr("Ready"), sub: qsTr("On") });
        } else if (sb.uefi) {
            out.push({ icon: "monitor", title: qsTr("Secure Boot"), kind: "todo", status: qsTr("To do"),
                       sub: qsTr("Switched off in this PC's firmware") });
        } else {
            out.push({ icon: "monitor", title: qsTr("Secure Boot"), kind: "problem", status: qsTr("Not available"),
                       sub: qsTr("This PC started the old way (legacy BIOS), which has no Secure Boot") });
        }

        const keys = (s.fido2 || {}).devices || [];
        if (keys.length > 0) {
            out.push({ icon: "security-key", title: qsTr("Security key"), kind: "ready", status: qsTr("Ready"),
                       sub: keys.length === 1 ? qsTr("%1 plugged in").arg(keys[0].name) : qsTr("%1 keys plugged in").arg(keys.length) });
        } else {
            out.push({ icon: "security-key", title: qsTr("Security key"), kind: "todo", status: qsTr("Plug in later"),
                       sub: qsTr("None plugged in. A YubiKey 5 or any FIDO2 key works") });
        }

        out.push({ icon: "moon", title: qsTr("Sleep"), kind: "ready", status: qsTr("Ready"),
                   sub: wizard.canHibernate && !wizard.secureBootOn
                        ? qsTr("Goes cold by hibernating to the encrypted disk")
                        : qsTr("Goes cold by wiping the key from memory") });

        if ((s.fingerprint || {}).reader) {
            out.push({ icon: "fingerprint", title: qsTr("Fingerprint reader"), kind: "ready", status: qsTr("Ready"),
                       sub: qsTr("Found. Never used to open the disk") });
        }

        const nv = s.nvidia || {};
        if (nv.present) {
            if (nv.driver_loaded && !wizard.secureBootOn) {
                out.push({ icon: "bolt", title: qsTr("Graphics"), kind: "problem", status: qsTr("Check"),
                           sub: qsTr("NVIDIA's own driver needs Loomra OS's key in the firmware before Secure Boot goes on") });
            } else {
                out.push({ icon: "bolt", title: qsTr("Graphics"), kind: "ready", status: qsTr("Ready"),
                           sub: nv.driver_loaded ? qsTr("NVIDIA, with its own driver running") : qsTr("NVIDIA, on the open driver") });
            }
        }

        const policy = s.tpm_policy || {};
        if (policy.warning) {
            out.push({ icon: "warning", title: qsTr("Start-up check"), kind: "problem", status: qsTr("Heads up"),
                       sub: qsTr("Start-up has changed since the chip last checked it, so the next start may ask for your recovery key") });
        }
        return out;
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Repeater {
            model: page.rows

            ProtectRow {
                id: checkRow
                required property var modelData
                Layout.fillWidth: true
                iconName: modelData.icon
                title: modelData.title
                subtitle: modelData.sub

                ProtectStatus {
                    kind: checkRow.modelData.kind
                    text: checkRow.modelData.status
                }
            }
        }
    }

    RowLayout {
        visible: page.pc.seconds !== undefined
        spacing: 12

        PathIcon {
            name: "check"
            size: 15
            color: UI.Style.success
        }

        UI.Label {
            text: Format.count(page.checkSeconds, qsTr("Checked in 1 second. Nothing was changed."), qsTr("Checked in %n seconds. Nothing was changed.", "", page.checkSeconds))
            size: 13
            color: UI.Style.success
        }
    }
}
