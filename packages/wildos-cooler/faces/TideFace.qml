import QtQuick
import QtQuick.Shapes
import "FaceMath.js" as FaceMath

// Liquid's wallpaper look made bolder: the wave rises with the
// temperature, its crest a solid white line, inside a thick rim, and the
// number heavy above it. It keeps its own colours.
FaceBase {
    id: face

    readonly property real lead: number("cpuTemp", 54)
    readonly property real liquid: number("liquidTemp", 34)
    readonly property real level: 480 - filled(lead) * 120

    function waveY(x, speed, height) {
        return level + Math.sin(x / 120 + time * speed) * height
                + Math.sin(x / 67 - time * speed * 0.7) * height * 0.35
    }

    // The wave's top edge every 16 units, raised by `lift`.
    function crest(speed, height, lift) {
        const points = []
        for (let x = 0; x <= 640; x += 16)
            points.push(Qt.point(x, waveY(x, speed, height) + lift))
        return points
    }

    function body(speed, height, lift) {
        return [Qt.point(0, 640)].concat(crest(speed, height, lift), [Qt.point(640, 640)])
    }

    Shape {
        width: 640
        height: 640
        preferredRendererType: Shape.GeometryRenderer

        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: 320; centerY: 190; centerRadius: 480
                focalX: 320; focalY: 190
                GradientStop { position: 0; color: "#161d3f" }
                GradientStop { position: 1; color: "#04050a" }
            }
            PathRectangle { width: 640; height: 640 }
        }
    }

    // The back wave, at 0.4 under the front one.
    Shape {
        width: 640
        height: 640
        opacity: 0.4
        preferredRendererType: Shape.GeometryRenderer

        LinearGradient {
            id: water
            x1: 0; y1: face.level - 30
            x2: 0; y2: 640
            GradientStop { position: 0; color: "#7fb0ff" }
            GradientStop { position: 0.55; color: "#8d7df0" }
            GradientStop { position: 1; color: "#f08fb0" }
        }

        ShapePath {
            strokeColor: "transparent"
            fillGradient: water
            PathPolyline { path: face.body(0.8, 22, -20) }
        }
    }

    Shape {
        width: 640
        height: 640
        preferredRendererType: Shape.GeometryRenderer
        ShapePath {
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                x1: 0; y1: face.level - 30
                x2: 0; y2: 640
                GradientStop { position: 0; color: "#7fb0ff" }
                GradientStop { position: 0.55; color: "#8d7df0" }
                GradientStop { position: 1; color: "#f08fb0" }
            }
            PathPolyline { path: face.body(1.1, 18, 0) }
        }

        ShapePath {
            strokeColor: Qt.rgba(1, 1, 1, 0.9)
            strokeWidth: 7
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.FlatCap
            PathPolyline { path: face.crest(1.1, 18, 0) }
        }
    }

    Shape {
        width: 640
        height: 640
        preferredRendererType: Shape.GeometryRenderer

        ShapePath {
            strokeColor: "transparent"
            fillRule: ShapePath.OddEvenFill
            fillGradient: LinearGradient {
                x1: 0; y1: 0; x2: 640; y2: 640
                GradientStop { position: 0; color: "#7fb0ff" }
                GradientStop { position: 1; color: "#f08fb0" }
            }
            PathAngleArc { centerX: 320; centerY: 320; radiusX: 318; radiusY: 318; startAngle: 0; sweepAngle: 360 }
            PathAngleArc { centerX: 320; centerY: 320; radiusX: 304; radiusY: 304; startAngle: 0; sweepAngle: 360; moveToStart: true }
        }
    }

    Mark {
        visible: face.showMark
        x: 320 - size / 2
        y: 112 - size / 2
        size: 36
    }

    BoldReading {
        baseY: 318
        size: 200
        labelSize: 32
        value: FaceMath.digits(face.lead)
        label: face.leadName
        pair: face.pairValue
    }

    MidText {
        visible: face.has(face.liquid)
        midY: 556
        size: 32
        font.weight: 600
        color: Qt.rgba(1, 1, 1, 0.92)
        text: qsTr("Liquid %1°").arg(FaceMath.digits(face.liquid))
    }
}
