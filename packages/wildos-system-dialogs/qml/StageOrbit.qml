import QtQuick
import QtQuick.Shapes
import WildOS.UI as UI

// The step under way: the Updates orbit ring at rest, two arcs opposite
// each other turning on a faint ring. Drawn in a 24 box like the line
// icons. It keeps turning with reduced motion, as the other busy marks do,
// since a still ring would read as stuck.
Item {
    id: orbit

    property color color: UI.Style.accent

    implicitWidth: 16
    implicitHeight: 16

    Shape {
        width: 24
        height: 24
        preferredRendererType: Shape.GeometryRenderer
        transform: Scale {
            xScale: orbit.width / 24
            yScale: orbit.height / 24
        }

        ShapePath {
            strokeColor: Qt.rgba(orbit.color.r, orbit.color.g, orbit.color.b, 0.18)
            strokeWidth: 2.2
            fillColor: "transparent"
            PathAngleArc { centerX: 12; centerY: 12; radiusX: 8.6; radiusY: 8.6; startAngle: 0; sweepAngle: 360 }
        }
    }

    Item {
        id: arcs
        width: orbit.width
        height: orbit.height

        Shape {
            width: 24
            height: 24
            preferredRendererType: Shape.GeometryRenderer
            transform: Scale {
                xScale: orbit.width / 24
                yScale: orbit.height / 24
            }

            ShapePath {
                strokeColor: orbit.color
                strokeWidth: 2.2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathAngleArc { centerX: 12; centerY: 12; radiusX: 8.6; radiusY: 8.6; startAngle: -86; sweepAngle: 82 }
            }

            ShapePath {
                strokeColor: orbit.color
                strokeWidth: 2.2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathAngleArc { centerX: 12; centerY: 12; radiusX: 8.6; radiusY: 8.6; startAngle: 94; sweepAngle: 82 }
            }
        }

        RotationAnimator on rotation {
            running: orbit.visible && orbit.Window.visibility !== Window.Hidden
            from: 0
            to: 360
            duration: 1600
            loops: Animation.Infinite
        }
    }
}
