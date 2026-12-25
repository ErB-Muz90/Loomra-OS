import QtQuick
import QtQuick.Shapes

// A thick arc round the middle of the face, from `from` to `to` (radians,
// clockwise from three o'clock, as the model draws them). It is one colour,
// or blends from `start` to `end` along the ring: `end` is reached `reach`
// of the way round from `gradientAt` and holds from there. Qt's Shapes have
// no gradient strokes, so the arc is drawn as a filled band with round ends.
Item {
    id: arc

    property real radius: 246
    property real thickness: 44
    property real from: 0
    property real to: Math.PI
    property bool roundEnds: true
    property color colour: "#ffffff"
    property bool blended: false
    property color start: colour
    property color end: colour
    property real gradientAt: from
    property real reach: 1

    readonly property bool shown: to - from > 0.0001
    // A see-through arc is drawn solid and faded as a whole, so its round
    // ends do not show darker where they overlap the band.
    readonly property bool faded: !blended && colour.a < 1
    readonly property color solid: Qt.rgba(colour.r, colour.g, colour.b, 1)

    opacity: faded ? colour.a : 1
    layer.enabled: faded
    layer.smooth: true
    readonly property real outer: radius + thickness / 2
    readonly property real inner: radius - thickness / 2

    // The band's edge: along the outside of the arc a degree at a time,
    // then back along the inside.
    readonly property var outline: {
        const steps = Math.max(2, Math.ceil(Math.abs(to - from) / (Math.PI / 180)))
        const points = []
        for (let i = 0; i <= steps; ++i) {
            const a = from + (to - from) * i / steps
            points.push(Qt.point(320 + outer * Math.cos(a), 320 + outer * Math.sin(a)))
        }
        for (let i = steps; i >= 0; --i) {
            const a = from + (to - from) * i / steps
            points.push(Qt.point(320 + inner * Math.cos(a), 320 + inner * Math.sin(a)))
        }
        points.push(points[0])
        return points
    }

    function degrees(radians) {
        return radians * 180 / Math.PI
    }

    // The colour the blend has at an angle, for the round ends.
    function colourAt(angle) {
        if (!blended)
            return solid
        const turn = 2 * Math.PI
        let p = ((angle - gradientAt) % turn + turn) % turn / turn
        const f = Math.min(1, p / reach)
        return Qt.rgba(start.r + (end.r - start.r) * f, start.g + (end.g - start.g) * f,
                       start.b + (end.b - start.b) * f, start.a + (end.a - start.a) * f)
    }

    width: 640
    height: 640

    Shape {
        visible: arc.shown
        anchors.fill: parent
        preferredRendererType: Shape.GeometryRenderer

        ShapePath {
            strokeColor: "transparent"
            fillColor: arc.blended ? "transparent" : arc.solid
            // Qt's conical gradient runs the other way round from the
            // model's, from its angle counter-clockwise, so the stops are
            // mirrored and the angle turned over.
            fillGradient: arc.blended ? blend : null
            PathPolyline { path: arc.outline }
        }
    }

    ConicalGradient {
        id: blend
        centerX: 320
        centerY: 320
        angle: -arc.degrees(arc.gradientAt)
        GradientStop { position: 0; color: arc.end }
        GradientStop { position: Math.max(0.0001, 1 - arc.reach); color: arc.end }
        GradientStop { position: 1; color: arc.start }
    }

    Repeater {
        model: arc.shown && arc.roundEnds ? [arc.from, arc.to] : []

        Rectangle {
            required property real modelData
            x: 320 + arc.radius * Math.cos(modelData) - width / 2
            y: 320 + arc.radius * Math.sin(modelData) - height / 2
            width: arc.thickness
            height: arc.thickness
            radius: arc.thickness / 2
            color: arc.colourAt(modelData)
        }
    }
}
