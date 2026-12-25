import QtQuick
import QtQuick.Shapes

// The Loomra OS mark as the board draws it: two shapes in a 150 unit box.
Item {
    id: mark

    property real size: 38
    property color colour: "#ffffff"

    width: size
    height: size
    opacity: 0.95

    Shape {
        x: -18 * mark.size / 150
        y: 10.5 * mark.size / 150
        scale: mark.size / 150
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.GeometryRenderer

        ShapePath {
            strokeColor: "transparent"
            fillColor: mark.colour
            PathSvg { path: "M54 17 L92 17 L69 76 L100 76 L108 67 L145 67 L125 105 L115 112 L41 112 L26 102 L24 92Z" }
        }

        ShapePath {
            strokeColor: "transparent"
            fillColor: mark.colour
            PathSvg { path: "M148.5 17 L162 40 L148.5 63 L135 40Z" }
        }
    }
}
