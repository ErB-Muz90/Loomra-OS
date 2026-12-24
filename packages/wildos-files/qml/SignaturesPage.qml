pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI

// Properties > Digital Signatures, for Windows programs and installers:
// the signature list as Windows sets it out, and for the one picked
// whether it checks out and who vouched for the signer.
ColumnLayout {
    id: page

    required property Signatures signatures
    property int picked: 0
    readonly property var current: signatures.list[Math.min(picked, signatures.list.length - 1)] ?? null

    spacing: 12

    UI.Label {
        text: qsTr("Signature list")
        font.weight: UI.Style.weightSemiBold
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: table.implicitHeight + 8
        radius: UI.Style.radiusSm
        color: UI.Style.surfaceSunken
        border.width: 1
        border.color: UI.Style.borderField

        Column {
            id: table
            x: 4
            y: 4
            width: parent.width - 8

            Row {
                x: 8
                height: 28
                UI.Label { width: table.width * 0.44; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Name of signer"); size: 12; color: UI.Style.inkMuted }
                UI.Label { width: table.width * 0.2; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Digest algorithm"); size: 12; color: UI.Style.inkMuted }
                UI.Label { width: table.width * 0.34; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Timestamp"); size: 12; color: UI.Style.inkMuted }
            }

            Repeater {
                model: page.signatures.list

                delegate: T.AbstractButton {
                    id: sigRow

                    required property var modelData
                    required property int index

                    width: table.width
                    implicitHeight: 32
                    hoverEnabled: true
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.signer
                    Accessible.selected: index === page.picked
                    onClicked: page.picked = index

                    background: Rectangle {
                        radius: UI.Style.radiusMenuRow
                        color: sigRow.index === page.picked ? UI.Style.accentSelected : sigRow.hovered ? UI.Style.surfaceHover : "transparent"
                    }

                    contentItem: Row {
                        leftPadding: 8
                        UI.Label { width: table.width * 0.44; anchors.verticalCenter: parent.verticalCenter; text: sigRow.modelData.signer.length > 0 ? sigRow.modelData.signer : qsTr("Not available") }
                        UI.Label { width: table.width * 0.2; anchors.verticalCenter: parent.verticalCenter; text: sigRow.modelData.digest }
                        UI.Label { width: table.width * 0.34; anchors.verticalCenter: parent.verticalCenter; text: sigRow.modelData.shortTimestamp.length > 0 ? sigRow.modelData.shortTimestamp : qsTr("Not available") }
                    }
                }
            }
        }
    }

    RowLayout {
        visible: !!page.current
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 10

        UI.Icon {
            Layout.alignment: Qt.AlignTop
            name: page.current && page.current.ok ? "shield-check" : "shield-alert"
            size: 20
            color: page.current && page.current.ok ? UI.Style.success : UI.Style.danger
        }
        UI.Label {
            Layout.fillWidth: true
            text: page.current && page.current.ok ? qsTr("This digital signature is OK.")
                : qsTr("This digital signature is not valid. The file may have been changed since it was signed, or the signer isn't one Loomra OS trusts.")
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    GridLayout {
        visible: !!page.current
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 12
        rowSpacing: 8

        // A signature that no longer matches the file is not unpacked any
        // further, so it has no signer to show.
        readonly property bool known: !!page.current && page.current.signer.length > 0

        UI.Label { visible: parent.known; Layout.preferredWidth: 120; text: qsTr("Signed by"); color: UI.Style.inkMuted }
        UI.Label { visible: parent.known; Layout.fillWidth: true; text: page.current ? page.current.signer : ""; wrapMode: Text.Wrap }
        UI.Label { visible: parent.known; Layout.preferredWidth: 120; text: qsTr("Issued by"); color: UI.Style.inkMuted }
        UI.Label { visible: parent.known; Layout.fillWidth: true; text: page.current ? page.current.issuer : ""; wrapMode: Text.Wrap }
        UI.Label { visible: parent.known; Layout.preferredWidth: 120; text: qsTr("Signing time"); color: UI.Style.inkMuted }
        UI.Label { visible: parent.known; Layout.fillWidth: true; text: page.current && page.current.timestamp.length > 0 ? page.current.timestamp : qsTr("Not available"); wrapMode: Text.Wrap }
    }

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("Checked against the certificate authorities Loomra OS trusts, without going online, so a certificate withdrawn since is not caught.")
        size: 12
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
}
