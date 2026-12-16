import QtQuick

// A rounded rectangle's drop shadow or glow, the same as MultiEffect's
// (shadowBlur, blurMax, offsets) but with no layer: a layer and MultiEffect
// keep the item and four or five blurred copies of it in graphics memory,
// at the screen's full density, for as long as the item exists. This draws
// the same thing in one pass from the rectangle's size.
//
// Use it in place of the rectangle, with the rectangle's colour and border
// as surfaceColor and border*, or under an item that is only a container
// (a sibling before it, or its child with z: -1). It draws the rectangle
// itself because MultiEffect thins a see-through source where its shadow
// shows through, and only drawing the two together keeps that. With no
// surfaceColor the shadow is of an opaque rectangle drawn by something
// else, and nothing is drawn over it.
//
// It takes no input and draws blurMax past the rectangle on every side,
// clipped there as MultiEffect clips.
Item {
    id: root

    property real radius: 0
    // MultiEffect's shadowColor, shadowBlur, blurMax and offsets.
    property color color: Qt.rgba(0, 0, 0, 1)
    property real blur: 1.0
    property int blurMax: 32
    property real horizontalOffset: 0
    property real verticalOffset: 0
    // Grows the shape that casts the shadow, as CSS's spread.
    property real spread: 0

    // The rectangle itself, drawn over the shadow.
    property color surfaceColor: "transparent"
    property real borderWidth: 0
    property color borderColor: "transparent"
    // Leaves the rectangle clear and draws only the shadow around it, for
    // glass drawn separately that the shadow must not darken from below.
    // surfaceColor's alpha still sets how strong the shadow is.
    property bool cutOut: false

    // Fluent's second, ambient layer: a tight shadow all round under the
    // key one (Style.shadowAmbient), so a surface sits on the page. Clear
    // by default, and then nothing more is drawn.
    property color ambientColor: "transparent"
    property int ambientBlur: Style.shadowAmbientBlur

    readonly property int padding: Math.max(0, blurMax)

    // MultiEffect's weights for the source and each blur, from
    // QQuickMultiEffectPrivate::getBlurWeights.
    function weightsFor(blurAmount: real, reach: int): var {
        const lod = Math.sqrt(blurAmount * reach / 64.0) * 1.2 - 0.2;
        const centres = [0.1, 0.3, 0.5, 0.7, 0.9, 1.1];
        const bw = centres.map(c => Math.max(0, Math.min(1, 1 - Math.abs(lod - c) * 2)));
        const sum = bw.reduce((a, b) => a + b, 0);
        const w = bw.map(b => sum > 0 ? b / sum : 0);
        // blurMax sets how many blurs MultiEffect makes; the weights of
        // the ones it does not make are dropped, not shared out.
        const blurs = reach > 32 ? 5 : reach > 16 ? 4 : reach > 0 ? 3 : 0;
        for (let i = blurs + 1; i < 6; ++i)
            w[i] = 0;
        if (reach <= 0)
            w[0] = 1;
        return w;
    }
    readonly property var weights: weightsFor(blur, blurMax)

    readonly property real castFill: surfaceColor.a > 0 ? surfaceColor.a : 1
    readonly property real castBorder: borderWidth > 0 && surfaceColor.a > 0 ? borderColor.a : castFill

    // One shadow pass: the key shadow with the rectangle over it, or the
    // ambient one, which leaves the rectangle to the pass drawn over it.
    component Pass: ShaderEffect {
        id: pass

        // Inline components do not see the file's ids.
        required property Item box
        property int reach: 0
        property var passWeights: [1, 0, 0, 0, 0, 0]
        property color shade: "transparent"
        property point offset: Qt.point(0, 0)
        property real cutOut: 0

        x: -reach
        y: -reach
        width: box.width + 2 * reach
        height: box.height + 2 * reach
        visible: box.width > 0 && box.height > 0 && shade.a > 0

        readonly property size itemSize: Qt.size(width, height)
        readonly property point centre: Qt.point(width / 2, height / 2)
        readonly property size halfSize: Qt.size(box.width / 2, box.height / 2)
        readonly property real radius: Math.max(0, Math.min(box.radius, box.width / 2, box.height / 2))
        readonly property real borderWidth: box.borderWidth
        readonly property color surfaceColor: box.surfaceColor
        readonly property color borderColor: box.borderWidth > 0 ? box.borderColor : box.surfaceColor
        readonly property color shadowRgb: Qt.rgba(shade.r, shade.g, shade.b, 1)
        readonly property real shadowAlpha: shade.a
        readonly property real spread: box.spread
        readonly property real castFill: box.castFill
        readonly property real castBorder: box.castBorder
        readonly property real castInset: box.borderWidth * (box.castFill - box.castBorder) / box.castFill
        // MultiEffect's first blur is half its padded size rounded up to a
        // multiple of 8, which makes every blur a touch smaller.
        readonly property size blurScale: Qt.size(width / (2 * Math.ceil(width / 16) * 8), height / (2 * Math.ceil(height / 16) * 8))
        readonly property vector4d weightsA: Qt.vector4d(passWeights[0], passWeights[1], passWeights[2], passWeights[3])
        readonly property vector2d weightsB: Qt.vector2d(passWeights[4], passWeights[5])

        fragmentShader: "shaders/boxshadow.frag.qsb"
    }

    Pass {
        box: root
        reach: Math.max(0, root.ambientBlur)
        passWeights: root.weightsFor(1.0, root.ambientBlur)
        shade: root.ambientColor
        cutOut: 1
    }

    Pass {
        box: root
        reach: root.padding
        passWeights: root.weights
        // A clear shadow still draws the rectangle itself.
        shade: root.color.a > 0 ? root.color : Qt.rgba(0, 0, 0, 0)
        visible: root.width > 0 && root.height > 0
        offset: Qt.point(root.horizontalOffset, root.verticalOffset)
        cutOut: root.cutOut ? 1 : 0
    }
}
