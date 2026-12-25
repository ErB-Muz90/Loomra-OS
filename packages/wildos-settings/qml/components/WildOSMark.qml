import QtQuick
import QtQuick.Shapes

// The Loomra OS mark on its own, in the logo's blue to rose, at any size:
// About's top card. The path is the logo's, drawn in its 150 unit box.
Item {
    id: mark

    property real size: 44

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
            strokeWidth: -1
            fillGradient: LinearGradient {
                x1: 0; y1: 17; x2: 0; y2: 113
                GradientStop { position: 0; color: "#b4caff" }
                GradientStop { position: 0.5; color: "#7d97ec" }
                GradientStop { position: 1; color: "#f0a3ae" }
            }
            PathSvg {
                path: "M37 17 L50.34 40 L64.75 64.84 L79.16 40 L92.5 17 L105.84 40 L134.26 89 L120.76 112.28 L92.5 63.55 L64.91 111.12 L23.66 40Z M148.5 17 L162 40 L148.5 63 L135 40Z"
            }
        }
    }
}
