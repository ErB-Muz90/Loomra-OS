import QtQuick
import WildOS.PDF
import WildOS.UI as UI

// Read aloud's controls, in the menu glass like the find bar: the
// paragraph before, play or pause, the next paragraph, stop, the reading's
// own volume, the page being read and close. The volume is here as well as
// on the taskbar so it can be reached when the taskbar is hidden or the
// window fills the screen.
Rectangle {
    id: bar

    // The widest the bar can be; the page number gives way first.
    property real maximumWidth: 10000
    // The volume to go back to when the speaker is clicked again.
    property int unmutedVolume: ReadAloud.volume > 0 ? ReadAloud.volume : 100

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

        ToolButton {
            id: speaker
            iconName: ReadAloud.volume > 0 ? "sound" : "sound-off"
            tip: ReadAloud.volume > 0 ? qsTr("Mute reading") : qsTr("Unmute reading")
            onClicked: {
                if (ReadAloud.volume > 0) {
                    bar.unmutedVolume = ReadAloud.volume;
                    ReadAloud.volume = 0;
                } else {
                    ReadAloud.volume = bar.unmutedVolume;
                }
            }
        }
        UI.Slider {
            id: volume
            anchors.verticalCenter: parent.verticalCenter
            width: 96
            height: 34
            flat: true
            wheelEnabled: true
            accessibleName: qsTr("Reading volume")
            value: ReadAloud.volume
            onMoved: ReadAloud.volume = Math.round(value)
        }

        UI.Label {
            id: pageLabel
            visible: bar.maximumWidth - 16 - row.spacing * 8 - 6 * speaker.width - volume.width >= width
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
