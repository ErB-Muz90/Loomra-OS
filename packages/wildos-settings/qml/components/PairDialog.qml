import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// Pairing a phone (Pair-Desktop.dc): first how to start it on the phone,
// then the six digit code both screens show, compared by the person before
// either side trusts the other. The phone finds this computer over
// Bluetooth and connects over the local network, or over a USB cable.
T.Dialog {
    id: dialog

    readonly property string pairState: PhoneLink.pairingState

    function start() {
        PhoneLink.startPairing();
        open();
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent ? parent.width - 48 : 480)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    modal: true
    focus: true
    padding: 28
    bottomPadding: 24
    closePolicy: T.Popup.CloseOnEscape

    onClosed: {
        if (pairState !== "done") {
            PhoneLink.cancelPairing();
        }
    }

    Connections {
        target: PhoneLink
        function onPairingChanged() {
            if (PhoneLink.pairingState === "done") {
                dialog.close();
            }
        }
    }

    T.Overlay.modal: Rectangle {
        color: UI.Style.scrim
    }

    background: UI.BoxShadow {
        radius: 14
        surfaceColor: Qt.rgba(24 / 255, 26 / 255, 34 / 255, 0.96)
        borderWidth: 1
        borderColor: Qt.rgba(1, 1, 1, 0.093)
        color: Qt.rgba(0, 0, 0, 0.5)
        verticalOffset: 30
        blur: 1.0
        blurMax: 64
    }

    contentItem: ColumnLayout {
        spacing: 18

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 30
                Layout.preferredHeight: 43
                Layout.leftMargin: 2
                radius: 6
                color: "#0c0e12"
                border.width: 1.8
                border.color: Qt.rgba(1, 1, 1, 0.55)

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height - 5.5
                    width: 9
                    height: 1.6
                    radius: 0.8
                    color: Qt.rgba(1, 1, 1, 0.55)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                UI.Label {
                    Layout.fillWidth: true
                    text: dialog.pairState === "code" || dialog.pairState === "confirming"
                        ? qsTr("Pair with %1?").arg(PhoneLink.pairingPeer)
                        : dialog.pairState === "failed" ? qsTr("Not paired") : qsTr("Pair a phone")
                    size: 18
                    font.weight: UI.Style.weightSemiBold
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    Accessible.role: Accessible.Heading
                }
                UI.Label {
                    Layout.fillWidth: true
                    text: dialog.pairState === "code" || dialog.pairState === "confirming"
                        ? qsTr("Connected")
                        : dialog.pairState === "failed" ? "" : qsTr("Waiting for your phone")
                    visible: text.length > 0
                    color: UI.Style.inkMuted
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: codeColumn.implicitHeight + 38
            radius: 12
            color: Qt.rgba(1, 1, 1, 0.051)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.07)

            ColumnLayout {
                id: codeColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 18
                spacing: 8

                UI.Label {
                    Layout.alignment: Qt.AlignHCenter
                    visible: dialog.pairState === "code" || dialog.pairState === "confirming"
                    text: PhoneLink.pairingCode
                    size: 44
                    font.weight: Font.Light
                    font.letterSpacing: 3.5
                    font.features: { "tnum": 1 }
                    Accessible.name: qsTr("Code %1").arg(PhoneLink.pairingCode.split("").join(" "))
                }

                UI.Spinner {
                    Layout.alignment: Qt.AlignHCenter
                    visible: dialog.pairState === "waiting"
                    running: visible
                }

                UI.Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: dialog.pairState === "code" ? qsTr("Check the same code is showing on your phone")
                        : dialog.pairState === "confirming" ? qsTr("Now choose Pair on your phone too")
                        : dialog.pairState === "failed" ? PhoneLink.pairingError
                        : qsTr("On your phone, open Settings > Computer and choose Pair. Keep Bluetooth on and both on the same Wi-Fi, or connect them with a cable.")
                    color: UI.Style.inkMuted
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("Pairing stays between these two devices. Nothing goes through the internet, and you can unpair from either side.")
            color: UI.Style.inkMuted
            lineHeight: 1.35
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
            }


            UI.Button {
                visible: dialog.pairState === "failed"
                kind: "primary"
                text: qsTr("Try again")
                onClicked: PhoneLink.startPairing()
            }

            UI.Button {
                visible: dialog.pairState === "code" || dialog.pairState === "confirming"
                enabled: dialog.pairState === "code"
                busy: dialog.pairState === "confirming"
                kind: "primary"
                text: qsTr("Codes match, pair")
                onClicked: PhoneLink.confirmPairing(true)
            }
            UI.Button {
                text: dialog.pairState === "failed" ? qsTr("Close") : qsTr("Cancel")
                onClicked: dialog.close()
            }
        }
    }
}
