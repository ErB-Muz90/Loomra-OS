import QtQuick
import QtQuick.Shapes
import "FaceMath.js" as FaceMath

// The temperature over the last minute: the number above a heavy line
// that ends in a dot at now.
FaceBase {
    id: face

    canPair: false

    readonly property real lead: number("cpuTemp", 54)
    readonly property var history: {
        const h = list("cpuHistory", [49, 50, 50, 52, 51, 53, 56, 60, 63, 62, 58, 55, 54, 52, 53, 54,
                                      49, 50, 50, 52, 51, 53, 56, 60, 63, 62, 58, 55, 54, 52, 53, 54,
                                      49, 50, 50, 52, 51, 53, 56, 54])
        return h.filter(v => typeof v === "number" && isFinite(v))
    }
    readonly property bool isHot: hot(lead)
    readonly property color startColour: isHot ? hotFrom : ringFrom
    readonly property color endColour: isHot ? hotTo : ringTo
    readonly property real lowest: FaceMath.lowest(history, 0) - 3
    readonly property real highest: FaceMath.highest(history, 0) + 3

    function point(i) {
        const n = Math.max(1, history.length - 1)
        const span = Math.max(1, highest - lowest)
        return Qt.point(150 + i / n * 340, 520 - (history[i] - lowest) / span * 110)
    }

    readonly property var points: {
        const out = []
        for (let i = 0; i < history.length; ++i)
            out.push(point(i))
        return out
    }

    Mark {
        visible: face.showMark
        x: 320 - size / 2
        y: 112 - size / 2
        size: 36
        colour: Qt.rgba(1, 1, 1, 0.62)
    }

    BoldNumber {
        baseY: 300
        size: 168
        labelSize: 28
        value: FaceMath.digits(face.lead)
        label: qsTr("%1, last minute").arg(face.leadName)
    }

    Tinted {
        visible: face.points.length > 1
        from: face.startColour
        to: face.endColour
        first: 150
        last: 490

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.GeometryRenderer
            ShapePath {
                strokeColor: "#ffffff"
                strokeWidth: 8
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathPolyline { path: face.points }
            }
        }
    }

    Rectangle {
        visible: face.points.length > 0
        readonly property point end: face.points.length ? face.points[face.points.length - 1] : Qt.point(0, 0)
        x: end.x - width / 2
        y: end.y - height / 2
        width: 36
        height: 36
        radius: 18
        color: face.endColour
        border.width: 6
        border.color: "#000000"
    }
}
