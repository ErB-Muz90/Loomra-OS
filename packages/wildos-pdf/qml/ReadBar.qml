import QtQuick
import WildOS.PDF
import WildOS.UI as UI

// Read aloud's controls, in the menu glass like the find bar: the
// paragraph before, play or pause, the next paragraph, stop, the page being
// read and close.
Rectangle {
    id: bar

    width: row.implicitWidth + 16
    height: 48
    radius: UI.Style.radiusMd
    color: UI.Style.glassMenu
    border.width: 1
    border.color: UI.Style.borderMenu

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2

        ToolButton {
            iconName: "media-previous"
            tip: qsTr("Previous paragraph")
            enabled: ReadAloud.page >= 0
            onClicked: ReadAloud.previousParagraph()
        }
        ToolButton {
            iconName: ReadAloud.playing ? "media-pause" : "play"
            tip: ReadAloud.playing ? qsTr("Pause") : qsTr("Play")
            onClicked: ReadAloud.playing ? ReadAloud.pause() : ReadAloud.play()
        }
        ToolButton {
            iconName: "media-next"
            tip: qsTr("Next paragraph")
            enabled: ReadAloud.page >= 0
            onClicked: ReadAloud.nextParagraph()
        }
        ToolButton {
            iconName: "stop"
            iconSize: 15
            tip: qsTr("Stop reading")
            enabled: ReadAloud.page >= 0
            onClicked: ReadAloud.stop()
        }

        UI.Label {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(84, implicitWidth)
            leftPadding: 8
            rightPadding: 6
            size: 12
            color: UI.Style.inkMuted
            text: ReadAloud.page >= 0 ? qsTr("Page %1").arg(ReadAloud.page + 1) : qsTr("Read aloud")
        }

        ToolButton {
            iconName: "close"
            iconSize: 13
            tip: qsTr("Close")
            onClicked: ReadAloud.close()
        }
    }
}
