import QtQuick
import QtQuick.Templates as T

// A thin accent bar for downloads, installs, copies and storage use, as
// WinUI draws it: a 3px accent fill over a 1px track. A thicker bar
// (`barHeight` above 4, as the drive bars in Files) keeps a track as thick
// as its fill. `warning` turns the fill Sand, as the drive bars in Files
// do above 90%.
T.ProgressBar {
    id: control

    property real barHeight: 3
    property bool warning: false
    readonly property real trackHeight: barHeight > 4 ? barHeight : 1

    implicitWidth: 200
    implicitHeight: barHeight

    background: Item {
        Rectangle {
            width: parent.width
            height: control.trackHeight
            anchors.verticalCenter: parent.verticalCenter
            radius: height / 2
            color: control.trackHeight > 1 ? Style.tone(0.10) : Style.inkAlpha(0.545, 0.446)
        }
    }

    contentItem: Item {
        clip: true

        Rectangle {
            visible: !control.indeterminate
            width: control.visualPosition * parent.width
            height: parent.height
            radius: control.barHeight / 2
            color: control.warning ? Style.warning : Style.accent
            Behavior on width {
                NumberAnimation { duration: Style.motionNormal; easing: Style.easeOut }
            }
        }

        Rectangle {
            id: sweep
            visible: control.indeterminate
            width: parent.width * 0.3
            height: parent.height
            radius: control.barHeight / 2
            color: Style.accent

            NumberAnimation on x {
                // Stops in hidden and minimised windows too (see Spinner).
                running: control.indeterminate && control.visible
                    && control.Window.visibility !== Window.Hidden
                    && control.Window.visibility !== Window.Minimized
                from: -sweep.width
                to: control.width
                duration: Style.busyCycle
                loops: Animation.Infinite
                easing.type: Easing.InOutQuad
            }
        }
    }
}
