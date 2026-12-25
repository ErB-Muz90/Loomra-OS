import QtQuick
import QtQuick.Shapes

// A dashed rounded outline drawn just inside the item's edges, as CSS draws
// `outline: dashed` with a negative offset.
Shape {
    id: outline

    property real radius: 12
    property real strokeWidth: 1.5
    property color color: "white"

    preferredRendererType: Shape.GeometryRenderer

    ShapePath {
        strokeColor: outline.color
        strokeWidth: outline.strokeWidth
        strokeStyle: ShapePath.DashLine
        dashPattern: [3, 2]
        fillColor: "transparent"

        PathRectangle {
            x: outline.strokeWidth / 2
            y: outline.strokeWidth / 2
            width: outline.width - outline.strokeWidth
            height: outline.height - outline.strokeWidth
            radius: Math.max(0, outline.radius - outline.strokeWidth / 2)
        }
    }
}
