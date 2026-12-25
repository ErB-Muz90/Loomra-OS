import QtQuick
import QtQuick.Shapes
import "FaceMath.js" as FaceMath

// A large clock over slow drifting glows, the seconds going round the rim,
// and the temperature in a line under the time. It keeps its own colours.
FaceBase {
    id: face

    property string timeFormat: "HH:mm"
    property string dateFormat: "dddd d MMMM"

    readonly property date now: reading("now", new Date(2026, 11, 1, 14, 32, 20)) ?? new Date()
    readonly property real lead: number("cpuTemp", 54)
    readonly property real seconds: now.getSeconds() / 60
    readonly property real hand: -Math.PI / 2 + Math.PI * 2 * seconds

    readonly property string tempLine: paired
        ? qsTr("CPU  %1°   GPU  %2°").arg(FaceMath.digits(lead)).arg(pairValue)
        : has(lead) ? qsTr("%1  %2°").arg(leadName).arg(FaceMath.digits(lead)) : ""

    Rectangle {
        width: 640
        height: 640
        color: "#07080f"
    }

    Repeater {
        // Colour, phase, radius.
        model: [["#6ea8ff", 0, 230], ["#8d7df0", 2.1, 210], ["#f08fb0", 4.2, 220]]

        Shape {
            required property var modelData
            readonly property real gx: 320 + 150 * Math.cos(face.time * 0.25 + modelData[1])
            readonly property real gy: 330 + 150 * Math.sin(face.time * 0.2 + modelData[1] * 1.3)
            readonly property color glow: modelData[0]
            width: 640
            height: 640
            preferredRendererType: Shape.GeometryRenderer
            ShapePath {
                strokeColor: "transparent"
                fillGradient: RadialGradient {
                    centerX: gx; centerY: gy; centerRadius: modelData[2] * 1.5
                    focalX: gx; focalY: gy
                    GradientStop { position: 0; color: FaceMath.alpha(glow, 0.5) }
                    GradientStop { position: 1; color: FaceMath.alpha(glow, 0) }
                }
                PathRectangle { width: 640; height: 640 }
            }
        }
    }

    Rectangle {
        width: 640
        height: 640
        color: Qt.rgba(4 / 255, 5 / 255, 10 / 255, 0.38)
    }

    RingArc {
        radius: 286
        thickness: 6
        from: 0
        to: Math.PI * 2
        roundEnds: false
        colour: Qt.rgba(1, 1, 1, 0.16)
    }

    RingArc {
        radius: 286
        thickness: 6
        from: -Math.PI / 2
        to: face.hand
        colour: "#ffffff"
    }

    Rectangle {
        x: 320 + 286 * Math.cos(face.hand) - 12
        y: 320 + 286 * Math.sin(face.hand) - 12
        width: 24
        height: 24
        radius: 12
        color: "#ffffff"
    }

    MidText {
        midY: 206
        size: 30
        font.weight: 500
        color: Qt.rgba(1, 1, 1, 0.8)
        text: Qt.locale().toString(face.now, face.dateFormat)
    }

    MidText {
        midY: 318
        size: 170
        font.weight: 700
        text: Qt.locale().toString(face.now, face.timeFormat)
    }

    MidText {
        midY: 434
        size: 34
        font.weight: 600
        color: Qt.rgba(1, 1, 1, 0.85)
        text: face.tempLine
    }
}
