import QtQuick
import QtQuick.Shapes
import WildOS.UI as UI

// The ring an install hidden from view leaves on the taskbar: a faint
// circle that fills with the install's progress, an arrow pointing down
// inside it, and sand in place of the accent while it waits for you. When
// the install cannot say how far along it is, a quarter of the ring turns
// instead. Drawn in a 24 box like the line icons.
Item {
    id: ring

    // 0 to 1, or below 0 when unknown.
    property real progress: -1
    property bool waiting: false
    property color ink: UI.Style.dark ? "#ffffff" : UI.Style.iconInk

    readonly property color fill: waiting ? (UI.Style.dark ? "#e6c07b" : "#8a6a1c") : UI.Style.accent
    readonly property bool known: progress >= 0
    property real shown: known ? Math.min(1, progress) : 0.25
    Behavior on shown {
        enabled: ring.known
        NumberAnimation { duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
    }

    implicitWidth: 20
    implicitHeight: 20

    Shape {
        width: 24
        height: 24
        preferredRendererType: Shape.GeometryRenderer
        transform: Scale {
            xScale: ring.width / 24
            yScale: ring.height / 24
        }

        ShapePath {
            strokeColor: Qt.rgba(ring.ink.r, ring.ink.g, ring.ink.b, 0.2)
            strokeWidth: 2.2
            fillColor: "transparent"
            PathAngleArc { centerX: 12; centerY: 12; radiusX: 8.6; radiusY: 8.6; startAngle: 0; sweepAngle: 360 }
        }

        ShapePath {
            strokeColor: ring.shown > 0 ? ring.fill : "transparent"
            strokeWidth: 2.2
            fillColor: "transparent"
            capStyle: ShapePath.FlatCap
            PathAngleArc {
                centerX: 12
                centerY: 12
                radiusX: 8.6
                radiusY: 8.6
                startAngle: -90 + ring.turn
                sweepAngle: 360 * Math.max(0.001, ring.shown)
            }
        }

        ShapePath {
            strokeColor: ring.ink
            strokeWidth: 1.9
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M12 7.8v7M9 12.2l3 3 3-3" }
        }
    }

    property real turn: 0
    NumberAnimation on turn {
        running: !ring.known && ring.visible
        from: 0
        to: 360
        duration: UI.Style.busyCycle
        loops: Animation.Infinite
    }
    onKnownChanged: if (known) turn = 0
}
