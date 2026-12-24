import QtQuick
import WildOS.UI as UI

// Matrix: falling code. The glyphs are drawn once into a strip, which the
// shader reads from; nothing else is drawn as text.
SaverBase {
    id: saver

    // The board's katakana and digits. Its browser drew the katakana at full
    // width from a Windows font; Noto Sans CJK, which Loomra OS installs for
    // Japanese, draws the same full-width ones.
    readonly property string glyphs: "アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン0123456789"
    // The board's 36 rows on a screen; fewer in a preview, where glyphs that
    // small would only be dots.
    readonly property int cell: small ? Math.max(6, Math.round(height / 16)) : Math.max(12, Math.round(height / 36))
    readonly property bool theme: option("colour", "green") === "theme"
    readonly property color accent: UI.Style.systemAccent
    // Sparse to dense: how long a column waits between runs.
    readonly property real amount: Math.max(0, Math.min(100, option("amount", 50)))

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    Row {
        id: strip
        visible: false
        Repeater {
            model: saver.glyphs.length
            Text {
                required property int index
                width: saver.cell
                height: saver.cell
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignTop
                text: saver.glyphs.charAt(index)
                color: "white"
                font.family: "Noto Sans CJK JP"
                font.pixelSize: Math.round(saver.cell * 0.82)
                renderType: Text.QtRendering
            }
        }
    }

    ShaderEffectSource {
        id: atlas
        sourceItem: strip
        hideSource: true
        smooth: false
        live: false
        textureSize: Qt.size(saver.cell * saver.glyphs.length, saver.cell)
        // The strip only changes when the size does.
        onTextureSizeChanged: scheduleUpdate()
    }

    ShaderEffect {
        anchors.fill: parent
        property size size: Qt.size(width, height)
        property real time: saver.time
        property real cell: saver.cell
        property real stepTime: 0.055 / saver.speed
        property real wait: 8 + (100 - saver.amount) * 0.4
        property real glyphs: saver.glyphs.length
        property color headColour: saver.theme ? Qt.tint(saver.accent, Qt.rgba(1, 1, 1, 0.82)) : "#d9ffe4"
        property color trailColour: saver.theme ? Qt.lighter(saver.accent, 1.25) : "#2fe070"
        property var atlas: atlas
        fragmentShader: "qrc:/qt/qml/WildOS/ScreenSavers/shaders/matrix.frag.qsb"
    }
}
