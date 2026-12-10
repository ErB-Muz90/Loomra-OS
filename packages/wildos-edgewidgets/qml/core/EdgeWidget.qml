import QtQuick
import QtQuick.Effects
import WildOS.UI

// The root of every widget's Widget.qml. The core sizes it and sets the
// first group of properties; the widget sets the second and puts its
// content inside, which lands in the padded area over the plate.
//
// As a card (left or right stack) the core makes it as wide as the stack
// and as tall as `implicitHeight`. As a strip (top or bottom) it is
// `stripWidth` wide and the strip's height tall. Lay content out to the
// item's own width and height, not to stackWidth or stripHeight.
//
// By default implicitHeight is the padding plus the implicitHeight of the
// first item put inside, so a widget whose content is one ColumnLayout
// needs to set nothing. Look and sizes follow the model's `.w` rules.
Item {
    id: widget

    // Set by the core.
    property string shape: "card"
    property real stackWidth: 232
    property real stripHeight: 110
    // Every animation, and every timer that only drives drawing, runs only
    // while this is true.
    property bool animate: false
    // Edit mode: content shows but takes no clicks.
    property bool editing: false
    // The Bare style: no plate, the widget sits on the wallpaper.
    property bool bare: false

    // Set by the widget.
    property string title
    property string iconName
    property real stripWidth: 200
    property bool available: true
    property bool online: false

    readonly property bool strip: shape === "strip"
    readonly property bool overclock: Theme.themeId === "overclock"

    readonly property real topPadding: strip ? 9 : 11
    readonly property real bottomPadding: topPadding
    readonly property real leftPadding: strip ? 12 : 13
    readonly property real rightPadding: leftPadding
    readonly property real availableWidth: Math.max(0, width - leftPadding - rightPadding)
    readonly property real availableHeight: Math.max(0, height - topPadding - bottomPadding)
    // The gap between rows of content.
    readonly property real spacing: strip ? 4 : 6

    // The model's colours, from the theme: --tx, --sub, --faint, --track,
    // --accent and the deeper accent its gradients end on.
    readonly property color ink: Style.ink
    readonly property color sub: Style.inkMuted
    readonly property color faint: Style.inkSubtle
    readonly property color track: Style.surfaceTrack
    readonly property color accent: Style.accent
    readonly property color accentDeep: Qt.darker(Style.accent, Style.dark ? 1.5 : 1.15)
    // Text sizes at 1x: the heading line, the big reading, the line under
    // it.
    readonly property real headingSize: 11.5
    readonly property real bigSize: strip ? 23 : 27
    readonly property real subSize: 12

    default property alias content: body.data

    implicitWidth: strip ? stripWidth : stackWidth - 16
    implicitHeight: strip ? stripHeight - 16 : topPadding + bottomPadding + (body.children.length > 0 ? body.children[0].implicitHeight : 0)

    BoxShadow {
        id: plate
        anchors.fill: parent
        visible: !widget.bare
        radius: 12
        surfaceColor: Style.glassFloat
        borderWidth: 1
        borderColor: widget.overclock ? Qt.alpha(Style.accent, 0.28) : Style.borderGlass

        // Overclock trades the drop shadow for its red glow.
        color: widget.overclock ? Qt.alpha(Style.accent, 0.14) : Qt.rgba(0, 0, 0, 0.18)
        verticalOffset: widget.overclock ? 0 : 8
        blur: 1.0
        blurMax: widget.overclock ? 22 : 24
    }

    Item {
        id: body
        x: widget.leftPadding
        y: widget.topPadding
        width: widget.availableWidth
        height: widget.availableHeight

        // Bare text needs a soft shadow to read on any wallpaper.
        layer.enabled: widget.bare
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Style.dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(1, 1, 1, 0.6)
            shadowVerticalOffset: 1
            shadowHorizontalOffset: 0
            shadowBlur: 0.5
            blurMax: 16
        }
    }
}
