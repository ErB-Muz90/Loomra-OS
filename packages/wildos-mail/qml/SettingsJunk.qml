import QtQuick
import QtQuick.Layouts
import WildOS.Mail
import WildOS.UI as UI

// Settings, Junk email: Outlook's blocked and safe senders. Block sender
// on a message fills the first list; anyone can add an address, or a whole
// domain as @example.com.
ColumnLayout {
    id: page

    spacing: 14

    component SenderList: UI.Card {
        id: card

        property string heading
        property var entries: []
        property string emptyText
        signal added(string entry)
        signal removed(string entry)

        Layout.fillWidth: true
        padding: 0

        ColumnLayout {
            width: parent.width
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 12
                Layout.topMargin: 10
                Layout.bottomMargin: 10
                spacing: 8
                UI.Label {
                    Layout.fillWidth: true
                    text: card.heading
                    size: 14
                    font.weight: UI.Style.weightSemiBold
                    elide: Text.ElideRight
                }
                UI.Button {
                    text: qsTr("Add")
                    iconName: "plus"
                    onClicked: {
                        adder.visible = true;
                        entryField.text = "";
                        entryField.forceActiveFocus();
                    }
                }
            }
            RowLayout {
                id: adder
                visible: false
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 12
                Layout.bottomMargin: 10
                spacing: 8
                UI.TextField {
                    id: entryField
                    Layout.fillWidth: true
                    placeholderText: qsTr("name@example.com or @example.com")
                    Accessible.name: card.heading
                    readonly property bool valid: /^[^\s@]*@[^\s@]+\.[^\s@]+$/.test(text.trim())
                    onAccepted: if (valid) addButton.clicked()
                    Keys.onEscapePressed: adder.visible = false
                }
                UI.Button {
                    id: addButton
                    kind: "primary"
                    text: qsTr("Add")
                    enabled: entryField.valid
                    onClicked: {
                        card.added(entryField.text.trim());
                        adder.visible = false;
                    }
                }
                UI.Button {
                    text: qsTr("Cancel")
                    onClicked: adder.visible = false
                }
            }
            UI.Label {
                visible: card.entries.length === 0
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 10
                Layout.bottomMargin: 12
                text: card.emptyText
                size: 13
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: card.entries
                delegate: Rectangle {
                    id: line
                    required property string modelData
                    Layout.fillWidth: true
                    implicitHeight: 40
                    color: lineHover.hovered ? MailStyle.paneHover : "transparent"

                    HoverHandler {
                        id: lineHover
                    }
                    Rectangle {
                        anchors.top: parent.top
                        width: parent.width
                        height: 1
                        color: UI.Style.borderSubtle
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 8
                        spacing: 10
                        UI.Label {
                            Layout.fillWidth: true
                            text: line.modelData
                            size: 13
                            elide: Text.ElideMiddle
                        }
                        UI.Label {
                            visible: line.modelData.startsWith("@")
                            text: qsTr("whole domain")
                            size: 12
                            color: UI.Style.inkMuted
                        }
                        UI.IconButton {
                            iconName: "close"
                            tip: qsTr("Remove %1").arg(line.modelData)
                            onClicked: card.removed(line.modelData)
                        }
                    }
                }
            }
        }
    }

    SenderList {
        heading: qsTr("Blocked senders and domains")
        entries: MailEngine.blockedSenders
        emptyText: qsTr("No one is blocked. Right-click a message and choose Block sender to add its sender here.")
        onAdded: entry => MailEngine.addBlockedSender(entry)
        onRemoved: entry => MailEngine.removeBlockedSender(entry)
    }
    SenderList {
        heading: qsTr("Safe senders and domains")
        entries: MailEngine.safeSenders
        emptyText: qsTr("No safe senders yet. Mail from people you add here is never moved to Junk email.")
        onAdded: entry => MailEngine.addSafeSender(entry)
        onRemoved: entry => MailEngine.removeSafeSender(entry)
    }
    UI.Label {
        Layout.fillWidth: true
        text: qsTr("Mail from a blocked sender goes straight to Junk email. Mail from a safe sender is never moved there.")
        size: 13
        color: UI.Style.inkMuted
        wrapMode: Text.WordWrap
    }
}
