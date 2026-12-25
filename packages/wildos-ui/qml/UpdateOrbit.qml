import QtQuick
import QtQuick.Shapes

// The Updates icon's motion, "Orbit ring": two arcs opposite each other on a
// faint ring. While checking they are short, orbit and breathe. The download
// (the first half of q) and the install (the second half) make them longer
// and slower, until they meet and close the ring as the install ends. Then a
// tick draws inside it. Drawn in a 24 by 24 box like the line icons.
//
// The taskbar Updates icon, the badge in its flyout and the banner on
// Settings > Updates all draw it, so they move the same way.
Item {
    id: orbit

    property color color: Style.iconInk
    // "checking", "download", "install" or "done".
    property string stage: "checking"
    // How far the stage has got, 0 to 1. Below 0 when it cannot say: the
    // arcs then wait at the start of the stage and keep orbiting.
    property real stageProgress: -1
    // False holds it still where it is (an install queued behind another).
    property bool running: true
    // Opened on a finished update: the tick is there already, not drawn.
    property bool settled: false

    implicitWidth: 24
    implicitHeight: 24

    readonly property real target: {
        const p = stageProgress < 0 ? 0 : Math.min(1, stageProgress);
        switch (stage) {
        case "download": return 0.5 * p;
        case "install": return 0.5 + 0.5 * p;
        case "done": return 1;
        default: return 0;
        }
    }

    // Overall progress as drawn. It follows the target smoothly and never
    // goes back within an update, as PackageKit's figures come in steps and
    // the taskbar reads them only every few seconds.
    property real q: 0
    // Seconds of motion so far.
    property real t: 0
    // Seconds since the update finished.
    property real since: settled ? 10 : 0

    readonly property real tickDraw: stage === "done" ? 1 - Math.pow(1 - Math.min(1, since / 0.8), 3) : 0

    property string lastStage: stage
    onStageChanged: {
        // A new check, or a new update after one finished, starts again.
        if (stage === "checking" || lastStage === "done") {
            q = 0;
        }
        if (stage === "done") {
            since = settled ? 10 : 0;
        }
        lastStage = stage;
    }
    onSettledChanged: if (settled) since = 10

    FrameAnimation {
        running: orbit.visible && (orbit.stage === "done" ? orbit.since < 0.8 : orbit.running)
        onTriggered: {
            const dt = Math.min(frameTime, 0.1);
            if (orbit.stage === "done") {
                orbit.since += dt;
                return;
            }
            orbit.t += dt;
            if (orbit.target > orbit.q) {
                orbit.q += (orbit.target - orbit.q) * (1 - Math.exp(-4 * dt));
            }
        }
    }

    readonly property real span: Math.PI * q + (1 - q) * (0.5 + 0.22 * Math.sin(2.1 * t + 1.2))
    readonly property real angle: (3.3 * t + 0.6 * Math.sin(2.1 * t)) * (1 - 0.7 * q) - Math.PI / 2 - span / 2

    function degrees(radians: real): real {
        return radians * 180 / Math.PI;
    }

    // The tick's two strokes, 62% of the icon's size around its centre,
    // drawn up to `k` of their length.
    function tickPoints(k: real): var {
        const s = 0.62;
        const pts = [[5.5, 12.6], [10, 17], [18.5, 7.6]].map(p => Qt.point(12 + (p[0] - 12) * s, 12 + (p[1] - 12) * s));
        const first = Math.hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
        const second = Math.hypot(pts[2].x - pts[1].x, pts[2].y - pts[1].y);
        let left = k * (first + second);
        if (left <= first) {
            const f = left / first;
            return [pts[0], Qt.point(pts[0].x + (pts[1].x - pts[0].x) * f, pts[0].y + (pts[1].y - pts[0].y) * f)];
        }
        const f = Math.min(1, (left - first) / second);
        return [pts[0], pts[1], Qt.point(pts[1].x + (pts[2].x - pts[1].x) * f, pts[1].y + (pts[2].y - pts[1].y) * f)];
    }

    Shape {
        width: 24
        height: 24
        preferredRendererType: Shape.GeometryRenderer
        transform: Scale {
            xScale: orbit.width / 24
            yScale: orbit.height / 24
        }

        // The whole ring: faint behind the arcs, full once finished.
        ShapePath {
            strokeColor: Qt.rgba(orbit.color.r, orbit.color.g, orbit.color.b, orbit.color.a * (orbit.stage === "done" ? 1 : 0.18))
            strokeWidth: 2.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: 12
                centerY: 12
                radiusX: 8.6
                radiusY: 8.6
                startAngle: 0
                sweepAngle: 360
            }
        }

        ShapePath {
            strokeColor: orbit.stage === "done" ? "transparent" : orbit.color
            strokeWidth: 2.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                moveToStart: true
                centerX: 12
                centerY: 12
                radiusX: 8.6
                radiusY: 8.6
                startAngle: orbit.degrees(orbit.angle)
                sweepAngle: orbit.degrees(orbit.span)
            }
        }

        ShapePath {
            strokeColor: orbit.stage === "done" ? "transparent" : orbit.color
            strokeWidth: 2.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                moveToStart: true
                centerX: 12
                centerY: 12
                radiusX: 8.6
                radiusY: 8.6
                startAngle: orbit.degrees(orbit.angle + Math.PI)
                sweepAngle: orbit.degrees(orbit.span)
            }
        }

        ShapePath {
            strokeColor: orbit.tickDraw > 0 ? orbit.color : "transparent"
            strokeWidth: 2.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathPolyline {
                path: orbit.tickPoints(Math.max(0.001, orbit.tickDraw))
            }
        }
    }
}
