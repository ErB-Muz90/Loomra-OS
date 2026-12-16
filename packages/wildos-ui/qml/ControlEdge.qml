import QtQuick

// WinUI's control edge (ControlElevationBorder) for a button-like control:
// a 1px stroke in borderControlTop with the last three pixels at the bottom
// in the stronger borderControlBottom, which gives the control its slightly
// raised look. Put it inside the control's background, which then draws no
// border of its own.
Item {
    id: edge

    property real radius: 0
    property color upperColor: Style.borderControlTop
    property color lowerColor: Style.borderControlBottom
    readonly property int lowerReach: 3

    anchors.fill: parent

    Item {
        width: parent.width
        height: Math.max(0, parent.height - edge.lowerReach)
        clip: true

        Rectangle {
            width: edge.width
            height: edge.height
            radius: edge.radius
            color: "transparent"
            border.width: 1
            border.color: edge.upperColor
        }
    }

    Item {
        id: lowerPart
        y: Math.max(0, parent.height - edge.lowerReach)
        width: parent.width
        height: parent.height - y
        clip: true

        Rectangle {
            y: -lowerPart.y
            width: edge.width
            height: edge.height
            radius: edge.radius
            color: "transparent"
            border.width: 1
            border.color: edge.lowerColor
        }
    }
}
