import QtQuick

// Keyboard focus, as WinUI draws it: a 2px ring in the strong ink hugging
// the control 3px out, with a 1px ring of the opposite colour inside it, so
// it shows on any fill, the accent included. Show it only for keyboard
// focus (visualFocus), never after a click.
Rectangle {
    id: ring

    property real targetRadius: Style.radiusSm

    anchors.fill: parent
    anchors.margins: -3
    radius: targetRadius + 3
    color: "transparent"
    border.width: 2
    border.color: Style.focusOuter

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: Math.max(0, ring.radius - 2)
        color: "transparent"
        border.width: 1
        border.color: Style.focusInner
    }
}
