import QtQuick
import QtQuick.Window
import WildOS.UI as UI
import org.wildos.overlays

// While recording: a small bar at the top of the screen in use with the time
// so far and Stop, in the Capture toolbar's glass. Print Screen, Win+Shift+R
// or Win+Shift+S again also stops it.
Window {
    id: bar

    readonly property var recorder: CaptureApp.recorder

    width: row.implicitWidth + 24
    height: 46
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    visible: recorder.recording
    title: qsTr("Recording")

    // On the screen in use, given while the window is hidden: a layer
    // surface takes its screen as it is made.
    function placeOnUserScreen(): void {
        for (const s of Qt.application.screens) {
            if (s.name === CaptureApp.primaryScreen) {
                bar.screen = s;
                return;
            }
        }
    }
    Component.onCompleted: placeOnUserScreen()
    Connections {
        target: CaptureApp
        function onPrimaryScreenChanged() {
            if (!bar.visible) {
                bar.placeOnUserScreen();
            }
        }
    }

    OverlayPlacement {
        window: bar
        edges: OverlayPlacement.Top
        marginTop: 24
        layer: OverlayPlacement.Overlay
        scope: "wildos-capture-recording"
    }

    UI.WindowFrame {
        window: bar
        radius: UI.Style.radiusMd
        shadowColor: UI.Style.shadowWindow
    }

    function clock(seconds: int): string {
        const m = Math.floor(seconds / 60);
        const s = seconds % 60;
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    Rectangle {
        anchors.fill: parent
        radius: UI.Style.radiusMd
        color: UI.Style.glassPanel
        border.width: 1
        border.color: UI.Style.borderContextMenu

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 12

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 10
                height: 10
                radius: 5
                color: UI.Style.danger
                visible: !bar.recorder.finishing
                SequentialAnimation on opacity {
                    running: bar.visible && !UI.Style.reducedMotion && !bar.recorder.finishing
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.35; duration: 700 }
                    NumberAnimation { to: 1; duration: 700 }
                }
            }

            UI.Spinner {
                anchors.verticalCenter: parent.verticalCenter
                visible: bar.recorder.finishing
                size: 14
            }

            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                size: 13
                font.features: { "tnum": 1 }
                // A report's recording stops by itself, so the bar says when.
                text: bar.recorder.finishing ? qsTr("Saving")
                    : bar.recorder.limit > 0 ? qsTr("%1 of %2").arg(bar.clock(bar.recorder.seconds)).arg(bar.clock(bar.recorder.limit))
                    : bar.clock(bar.recorder.seconds)
            }

            UI.Button {
                anchors.verticalCenter: parent.verticalCenter
                size: "small"
                kind: "primary"
                text: qsTr("Stop")
                enabled: !bar.recorder.finishing
                onClicked: bar.recorder.stop()
            }
        }
    }
}
