import QtQuick
import QtQuick.Shapes

// The Loomra OS mark on its tile, 64px, as the recovery boards draw it.
Item {
    implicitWidth: 64
    implicitHeight: 64

    Rectangle {
        anchors.fill: parent
        anchors.margins: 1.3
        radius: 15
        color: "#1b1d22"
    }

    Shape {
        // The mark's own box is 150 wide from x 18, y -10.5; it fills the
        // middle 74% of the tile.
        x: 64 * 0.13
        y: 64 * 0.13
        width: 64 * 0.74
        height: 64 * 0.74
        preferredRendererType: Shape.GeometryRenderer
        transform: [
            Translate { x: -18; y: 10.5 },
            Scale { xScale: 64 * 0.74 / 150; yScale: 64 * 0.74 / 150 }
        ]

        ShapePath {
            strokeWidth: 0
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                x1: 0; y1: 17; x2: 0; y2: 113
                GradientStop { position: 0; color: "#b4caff" }
                GradientStop { position: 0.5; color: "#7d97ec" }
                GradientStop { position: 1; color: "#f0a3ae" }
            }
            PathSvg { path: "M54 17 L92 17 L69 76 L100 76 L108 67 L145 67 L125 105 L115 112 L41 112 L26 102 L24 92Z M148.5 17 L162 40 L148.5 63 L135 40Z" }
        }
    }
}
