import QtQuick
import WildOS.UI as UI

// The time and date in the bottom left corner, over a shade that keeps them
// readable on any picture, as the board places them.
Item {
    id: clock

    property date now: new Date()

    Timer {
        // On the minute, then every minute.
        interval: 60000 - (clock.now.getSeconds() * 1000 + clock.now.getMilliseconds()) + 50
        running: clock.visible
        repeat: true
        onTriggered: clock.now = new Date()
    }

    Rectangle {
        y: parent.height * 0.6
        width: parent.width
        height: parent.height * 0.4
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0) }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.45) }
        }
    }

    Text {
        x: clock.width * 0.045
        y: clock.height * 0.9 - baselineOffset
        color: "white"
        font.family: UI.Style.fontFamily
        font.pixelSize: Math.max(1, clock.height * 0.09)
        font.weight: 300
        text: Qt.locale(UI.RegionFormat.time).toString(clock.now, UI.TimeFormat.shortFormat)
    }

    Text {
        x: clock.width * 0.048
        y: clock.height * 0.945 - baselineOffset
        color: "white"
        opacity: 0.9
        font.family: UI.Style.fontFamily
        font.pixelSize: Math.max(1, clock.height * 0.032)
        text: clock.now.toLocaleDateString(Qt.locale(UI.RegionFormat.time), "dddd d MMMM")
    }
}
