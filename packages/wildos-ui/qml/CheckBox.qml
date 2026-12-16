import QtQuick
import QtQuick.Templates as T

// The design's check box (BringFiles.dc, StarterApps.dc): a 20px square
// with a 6px radius, outlined at 1.5px when clear, accent filled with a
// 13px on-accent tick (stroke 3) when ticked. From wildos-welcome
// CheckMark, the only implementation that matches; wildos-files CheckRow
// draws 18px at radius 5. A partly ticked box shows a dash.
//
// The tick draws itself in from the left as the box is ticked and fades
// as it is cleared, as WinUI's does; with reduced motion it simply
// appears. Text may give an access key ("&Remember me", see Button).
T.CheckBox {
    id: control

    property int size: 13
    property bool accessKeys: true
    property bool previewHover: false
    property bool previewFocus: false

    readonly property bool lit: (hovered || previewHover) && enabled
    readonly property bool marked: checkState !== Qt.Unchecked
    readonly property bool ticked: checkState === Qt.Checked

    implicitWidth: indicator.width + (text.length > 0 ? spacing + label.implicitWidth : 0)
    implicitHeight: Math.max(28, label.implicitHeight)
    spacing: 10
    padding: 0
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    opacity: enabled ? 1 : Style.disabledOpacity
    Accessible.name: label.plainText

    // Qt Quick's buttons take Alt and the key marked in their text, but on
    // a check box, radio button or switch they only report a click, so the
    // control changes here, as it does on Windows. A click from the pointer
    // or Space comes after a press and is left alone.
    property bool pressedFirst: false
    onPressed: pressedFirst = true
    onCanceled: pressedFirst = false
    onClicked: {
        if (!pressedFirst && checkable && accessKeys && text.indexOf("&") >= 0 && AccessKeys.index(text) >= 0) {
            forceActiveFocus(Qt.ShortcutFocusReason);
            toggle();
            toggled();
        }
        pressedFirst = false;
    }

    // Set straight away when the box is made, drawn in or faded after.
    function showTick(animated: bool): void {
        tickIn.stop();
        tickOut.stop();
        if (!animated) {
            tick.width = ticked ? tick.full : 0;
            tick.opacity = ticked ? 1 : 0;
        } else if (ticked) {
            tick.width = 0;
            tickIn.start();
        } else if (tick.opacity > 0) {
            tickOut.start();
        }
    }
    onTickedChanged: showTick(Window.window !== null && Window.window.visible)
    Component.onCompleted: showTick(false)

    ParallelAnimation {
        id: tickIn
        NumberAnimation { target: tick; property: "width"; to: tick.full; duration: Style.motionNormal; easing: Style.easeOut }
        NumberAnimation { target: tick; property: "opacity"; to: 1; duration: Style.motionFast; easing: Style.easeOut }
    }
    SequentialAnimation {
        id: tickOut
        NumberAnimation { target: tick; property: "opacity"; to: 0; duration: Style.motionFast; easing.type: Style.easeExit }
        PropertyAction { target: tick; property: "width"; value: 0 }
    }

    indicator: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        radius: 6
        // Fades both ways in Fluent's 83ms. Held down, the box takes the
        // pressed fill rather than shrinking, as WinUI's does.
        Behavior on color {
            ColorAnimation { duration: Style.hoverDuration }
        }
        color: control.marked ? (control.down ? Style.accentPressed : control.lit ? Style.accentHover : Style.accent)
            : control.down ? Style.surfaceControlPressed : control.lit ? Style.surfaceHover : Style.surfaceHoverClear
        border.width: control.marked ? 0 : 1.5
        border.color: Style.toggleOffBorder

        // The tick, uncovered from the left the way it is drawn.
        Item {
            id: tick
            readonly property real full: 13
            x: (parent.width - full) / 2
            anchors.verticalCenter: parent.verticalCenter
            height: full
            clip: width < full
            visible: opacity > 0 && width > 0

            Icon {
                name: "checkmark"
                size: tick.full
                strokeWidth: 3
                color: Style.textOnAccent
            }
        }

        Rectangle {
            anchors.centerIn: parent
            width: 10
            height: 2.5
            radius: 1.25
            color: Style.textOnAccent
            opacity: control.checkState === Qt.PartiallyChecked ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                NumberAnimation { duration: Style.motionFast; easing: Style.easeOut }
            }
        }

        FocusRing {
            visible: control.visualFocus || control.previewFocus
            targetRadius: 6
        }
    }

    contentItem: AccessLabel {
        id: label
        visible: control.text.length > 0
        leftPadding: control.indicator.width + control.spacing
        source: control.text
        keys: control.accessKeys
        size: control.size
    }
}
