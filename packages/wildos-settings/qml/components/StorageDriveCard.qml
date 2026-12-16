import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// A drive's name, how much of it is used and free, and the bar.
UI.Card {
    id: card

    required property var volume
    readonly property real used: volume.total - volume.free

    implicitHeight: body.implicitHeight + 36

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 18
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            UI.Icon {
                name: card.volume.removable ? "usb" : "storage"
                size: 22
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                UI.Label {
                    Layout.fillWidth: true
                    text: card.volume.name
                    size: 15
                    font.weight: UI.Style.weightSemiBold
                    elide: Text.ElideRight
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: qsTr("%1 used of %2").arg(System.formatBytes(card.used)).arg(System.formatBytes(card.volume.total))
                    size: 12
                    color: UI.Style.inkMuted
                }
            }

            UI.Label {
                text: qsTr("%1 free").arg(System.formatBytes(card.volume.free))
                color: card.volume.total > 0 && card.volume.free / card.volume.total < 0.1 ? UI.Style.warning : UI.Style.accentText
            }
        }

        UI.ProgressBar {
            Layout.fillWidth: true
            barHeight: 8
            value: card.volume.total > 0 ? card.used / card.volume.total : 0
            // Nearly full is worth a glance, so it turns Sand.
            warning: value > 0.9
        }
    }
}
