import QtQuick
import QtQuick.Shapes
import WildOS.UI as UI

// The Loomra OS mark, filled, as the Loomra OS section's sidebar item and its
// summary bar draw it.
Item {
    id: mark

    property real size: 17
    property color color: UI.Style.inkAlpha(0.86, 0.86)

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 150
        height: 150
        preferredRendererType: Shape.GeometryRenderer
        transform: [
            Translate { x: -18; y: 10.5 },
            Scale { xScale: mark.size / 150; yScale: mark.size / 150 }
        ]

        ShapePath {
            strokeColor: "transparent"
            fillColor: mark.color
            PathSvg {
                path: "M54 17 L92 17 L69 76 L100 76 L108 67 L145 67 L125 105 L115 112 L41 112 L26 102 L24 92Z"
            }
        }

        ShapePath {
            strokeColor: "transparent"
            fillColor: mark.color
            PathSvg {
                path: "M148.5 17 L162 40 L148.5 63 L135 40Z"
            }
        }
    }
}
