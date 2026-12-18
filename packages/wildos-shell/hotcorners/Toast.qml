import QtQuick
import QtQuick.Window
import WildOS.UI as UI

// The short note a hot corner or edge shows when it switches something on
// or off ("Keep awake on"), in that corner or by that edge of the screen,
// for about a second and a half. It never takes the pointer or the keyboard.
Window {
    id: toast

    // KWin lets an internal window catch the pointer unless it carries this.
    readonly property bool outputOnly: true
    readonly property bool _q_showWithoutActivating: true

    readonly property int margin: 16

    flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.BypassWindowManagerHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    width: pill.width
    height: pill.height

    // across and down: 0 for the left or top, 1 the middle, 2 the right
    // or bottom.
    function showAt(text, area, across, down) {
        label.text = text;
        x = Math.round(across === 2 ? area.x + area.width - width - margin : across === 1 ? area.x + (area.width - width) / 2 : area.x + margin);
        y = Math.round(down === 2 ? area.y + area.height - height - margin : down === 1 ? area.y + (area.height - height) / 2 : area.y + margin);
        fade.stop();
        pill.opacity = 1;
        visible = true;
        fade.start();
    }

    Rectangle {
        id: pill

        width: label.implicitWidth + 32
        height: 40
        radius: UI.Style.radiusMd
        color: UI.Style.glassMenu
        border.width: 1
        border.color: UI.Style.borderMenu

        UI.Label {
            id: label
            anchors.centerIn: parent
            size: 13
            font.weight: UI.Style.weightSemiBold
        }
    }

    SequentialAnimation {
        id: fade
        PauseAnimation { duration: 1300 }
        NumberAnimation { target: pill; property: "opacity"; to: 0; duration: UI.Style.motionNormal; easing.type: UI.Style.easeExit }
        ScriptAction { script: toast.visible = false }
    }
}
