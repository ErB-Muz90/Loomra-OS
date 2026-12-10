import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Under the command bar while Rewind's timeline is open: which point the
// folder is shown at, that nothing in it can be changed, and the way out.
Rectangle {
    id: bar

    required property var timeline
    readonly property bool atNow: timeline.position >= timeline.moments.length - 1
    readonly property var moment: timeline.moments[timeline.position] ?? ({})
    signal backToNow()

    implicitHeight: 54
    color: UI.Style.accentSoft

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: UI.Style.accentBorder
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 12
        spacing: 12

        UI.Icon {
            name: "restore"
            size: 20
            color: UI.Style.accent
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            UI.Label {
                Layout.fillWidth: true
                text: bar.moment.label ?? ""
                size: 14
                font.weight: UI.Style.weightSemiBold
                elide: Text.ElideRight
            }

            UI.Label {
                Layout.fillWidth: true
                text: bar.atNow ? qsTr("This is the folder as it is now. Nothing here can be changed while Rewind is open.")
                                : qsTr("This is how the folder was. Nothing here can be changed.")
                size: 12
                color: UI.Style.inkMuted
                elide: Text.ElideRight
            }
        }

        UI.Button {
            text: qsTr("Back to now")
            onClicked: bar.backToNow()
        }
    }
}
