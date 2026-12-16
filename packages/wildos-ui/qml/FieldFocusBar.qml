import QtQuick

// The focus mark of a text field, as WinUI's TextBox shows it: the edge
// stays neutral and a 2px accent bar runs along the bottom, inside the
// field's rounded corners. Put it inside the field's background.
Item {
    id: bar

    property bool shown: false
    property real radius: 0
    property color color: Style.accent

    anchors.fill: parent
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity {
        NumberAnimation { duration: Style.hoverDuration }
    }

    // The bottom 2px of a rectangle shaped like the field, so the bar
    // follows the curve of the corners.
    Item {
        id: strip
        y: parent.height - 2
        width: parent.width
        height: 2
        clip: true

        Rectangle {
            y: -strip.y
            width: bar.width
            height: bar.height
            radius: bar.radius
            color: bar.color
        }
    }
}
