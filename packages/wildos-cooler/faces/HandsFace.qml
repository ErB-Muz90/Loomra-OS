import QtQuick
import QtQuick.Shapes

// A plain watch face: twelve dots, heavy white hands and a second hand in
// the ring's first colour.
FaceBase {
    id: face

    followsChoice: false

    readonly property date now: reading("now", new Date(2026, 11, 1, 14, 32, 20)) ?? new Date()
    readonly property real minutes: now.getMinutes() + now.getSeconds() / 60
    readonly property real hours: now.getHours() % 12 + minutes / 60

    // One hand: its angle, its length and how far it reaches behind the
    // middle.
    component Hand: ShapePath {
        property real a: 0
        property real length: 100
        property real back: 0
        strokeColor: "#ffffff"
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        startX: 320 - Math.cos(a) * back
        startY: 320 - Math.sin(a) * back
        PathLine { x: 320 + Math.cos(a) * length; y: 320 + Math.sin(a) * length }
    }

    function angle(share) {
        return share * Math.PI * 2 - Math.PI / 2
    }

    Repeater {
        model: 12

        Rectangle {
            required property int index
            readonly property real a: index / 12 * Math.PI * 2
            readonly property real r: index % 3 ? 9 : 12
            x: 320 + 250 * Math.cos(a) - r
            y: 320 + 250 * Math.sin(a) - r
            width: r * 2
            height: r * 2
            radius: r
            color: "#ffffff"
        }
    }

    Shape {
        width: 640
        height: 640
        preferredRendererType: Shape.GeometryRenderer

        Hand { a: face.angle(face.hours / 12); length: 140; strokeWidth: 16 }
        Hand { a: face.angle(face.minutes / 60); length: 214; strokeWidth: 12 }
        Hand { a: face.angle(face.now.getSeconds() / 60); length: 232; back: 44; strokeWidth: 5; strokeColor: face.ringFrom }
    }

    Rectangle {
        x: 307
        y: 307
        width: 26
        height: 26
        radius: 13
        color: face.ringFrom
    }

    Rectangle {
        x: 315
        y: 315
        width: 10
        height: 10
        radius: 5
        color: "#000000"
    }
}
