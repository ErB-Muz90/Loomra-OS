import QtQuick

// Loomra OS: the W in glass standing on a grid that runs to the horizon, with
// its reflection on the floor. Points of light lap its outline, and every so
// often the whole mark lights up. Laid out as the board does, in fractions of
// the screen's height.
SaverBase {
    id: saver

    readonly property real tall: height
    readonly property real horizon: tall * 0.62
    // Pixels per board unit: the W is 96 units tall.
    readonly property real unit: tall * 0.22 / 96
    readonly property real ox: width / 2 - 92.8 * unit
    readonly property real oy: horizon - tall * 0.03 - 112.3 * unit
    readonly property bool grid: option("grid", true)

    // Seconds between lighting up, 0 for never. It lights over the last five
    // seconds of each wait, as the board's 24 second loop does.
    readonly property real every: option("lightsUp", 30)
    readonly property real lit: {
        if (every <= 0) {
            return 0;
        }
        const u = time % every;
        const e = x => { x = Math.max(0, Math.min(1, x)); return x * x * (3 - 2 * x); };
        return e((u - (every - 5)) / 1.2) * (1 - e((u - (every - 2.8)) / 2.4));
    }

    Rectangle {
        anchors.fill: parent
        color: "#03040a"
    }

    // The horizon's glow: pink above the line, blue below.
    Rectangle {
        y: saver.horizon - saver.tall * 0.2
        width: saver.width
        height: saver.tall * 0.32
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(240 / 255, 163 / 255, 174 / 255, 0) }
            GradientStop { position: 0.62; color: Qt.rgba(240 / 255, 163 / 255, 174 / 255, 0.16) }
            GradientStop { position: 0.64; color: Qt.rgba(125 / 255, 151 / 255, 236 / 255, 0.2) }
            GradientStop { position: 1; color: Qt.rgba(125 / 255, 151 / 255, 236 / 255, 0) }
        }
    }

    component Mark: ShaderEffect {
        id: mark
        property bool reflection: false
        // Room round the outline for the glow to fade out.
        readonly property real margin: saver.tall * 0.16
        x: saver.ox + 23.66 * saver.unit - margin
        y: reflection ? saver.oy + 224.6 * saver.unit - 112.3 * saver.unit - margin : saver.oy + 17 * saver.unit - margin
        width: (162 - 23.66) * saver.unit + 2 * margin
        height: (112.3 - 17) * saver.unit + 2 * margin

        property size size: Qt.size(width, height)
        property point origin: Qt.point(saver.ox - x, (reflection ? saver.oy + 224.6 * saver.unit : saver.oy) - y)
        property real unit: saver.unit
        property real mirror: reflection ? 1 : 0
        property real strength: reflection ? 0.22 : 1
        property real lit: saver.lit
        property real time: saver.time
        property real screenHeight: saver.tall
        property color fillTop: "#b4caff"
        property color fillMiddle: "#7d97ec"
        property color fillBottom: "#f0a3ae"
        property color glowColour: "#7d97ec"
        property color runColour: "#b4caff"
        fragmentShader: "qrc:/qt/qml/WildOS/ScreenSavers/shaders/mark.frag.qsb"
    }

    Mark {
        reflection: true
    }

    // The floor fades to the ground colour towards the foot, over the
    // reflection.
    Rectangle {
        y: saver.horizon
        width: saver.width
        height: saver.height - saver.horizon
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(3 / 255, 4 / 255, 10 / 255, 0) }
            GradientStop { position: 0.75; color: Qt.rgba(3 / 255, 4 / 255, 10 / 255, 1) }
            GradientStop { position: 1; color: Qt.rgba(3 / 255, 4 / 255, 10 / 255, 1) }
        }
    }

    ShaderEffect {
        visible: saver.grid
        y: saver.horizon
        width: saver.width
        height: saver.height - saver.horizon
        property size size: Qt.size(width, height)
        property real screenWidth: saver.width
        property real time: saver.time
        property real lineWidth: Math.max(1, saver.tall / 700)
        fragmentShader: "qrc:/qt/qml/WildOS/ScreenSavers/shaders/floor.frag.qsb"
    }

    Rectangle {
        visible: saver.grid
        y: saver.horizon - height / 2
        width: saver.width
        height: Math.max(1, saver.tall / 700)
        color: Qt.rgba(240 / 255, 163 / 255, 174 / 255, 0.55)
    }

    Mark {}
}
