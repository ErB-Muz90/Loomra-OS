import QtQuick
import QtQuick.Layouts
import WildOS.Mail
import WildOS.UI as UI

// Undo send (the Mail additions board): "Sending to Maya Price", a bar
// running down the seconds set in Settings, and Undo, which brings the
// message back as a draft. Same glass, size and motion as the bar after
// deleting (UndoBar), so the two read as one.
Rectangle {
    id: bar

    property string name
    property int seconds: 10
    property bool shown: false

    signal undo()

    function show(who, wait) {
        name = who;
        seconds = wait;
        shown = true;
        progress.restart();
    }

    implicitWidth: Math.min(row.implicitWidth + 32, 560)
    implicitHeight: 48
    radius: UI.Style.radiusMd
    // Drawn with its shadow below, so it floats over the list as Windows
    // toasts do rather than looking pasted on.
    color: "transparent"
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity {
        NumberAnimation {
            duration: bar.shown ? UI.Style.motionNormal : UI.Style.motionFast
            easing: bar.shown ? UI.Style.easeOut : ({ type: UI.Style.easeExit })
        }
    }
    transform: Translate {
        y: UI.Style.reducedMotion ? 0 : (1 - bar.opacity) * 12
    }
    UI.BoxShadow {
        anchors.fill: parent
        z: -1
        radius: bar.radius
        surfaceColor: UI.Style.glassMenu
        borderWidth: 1
        borderColor: UI.Style.borderMenu
        color: UI.Style.shadowFlyout
        verticalOffset: 8
        blurMax: 24
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: label.text

    // The time left is the send itself: when it runs out the message goes,
    // and the bar with it.
    NumberAnimation {
        id: progress
        target: track
        property: "done"
        from: 0
        to: 1
        duration: bar.seconds * 1000
        onFinished: bar.shown = false
    }

    RowLayout {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 16
        width: parent.width - 32
        spacing: 14

        UI.Label {
            id: label
            Layout.fillWidth: true
            Layout.maximumWidth: 300
            text: bar.name.length > 0 ? qsTr("Sending to %1").arg(bar.name) : qsTr("Sending")
            elide: Text.ElideRight
        }
        Rectangle {
            id: track
            property real done: 0
            implicitWidth: 90
            implicitHeight: 4
            radius: 2
            color: UI.Style.tone(0.16)
            Accessible.role: Accessible.ProgressBar
            Rectangle {
                width: parent.width * (1 - track.done)
                height: parent.height
                radius: 2
                color: UI.Style.accent
            }
        }
        UI.Button {
            size: "small"
            text: qsTr("Undo")
            iconName: "undo"
            onClicked: {
                progress.stop();
                bar.shown = false;
                bar.undo();
            }
        }
    }
}
