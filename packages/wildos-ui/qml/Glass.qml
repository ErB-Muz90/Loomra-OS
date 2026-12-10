import QtQuick

// A glass surface for things that are not windows: flyouts, popovers,
// the taskbar pills. `level` picks the token (bar, panel, menu, dialog,
// window, deep) and its matching radius and shadow from the design system:
// bar r20 with shadow-bar, panel r20 (Start uses r22) with shadow-flyout,
// menu r14. The compositor's blur is the host's job (Plasma dialogs,
// WindowFrame); without it this is still the right tint.
Rectangle {
    id: glass

    property string level: "panel"
    property bool shadow: true
    property bool topHighlight: !Style.dark && (level === "bar" || level === "panel")

    readonly property color surfaceColor: level === "bar" ? Style.glassBar
         : level === "menu" ? Style.glassMenu
         : level === "dialog" ? Style.glassDialog
         : level === "window" ? Style.glassWindow
         : level === "deep" ? Style.glassWindowDeep
         : Style.glassPanel
    readonly property color edgeColor: level === "menu" ? Style.borderMenu : Style.borderGlass

    radius: level === "bar" || level === "panel" ? Style.radiusXl : level === "dialog" ? Style.radiusDialog : Style.radiusLg
    // With the shadow, BoxShadow draws the glass and its edge under the
    // content, blended with the shadow as the effect it replaces did.
    color: shadow ? "transparent" : surfaceColor
    border.width: shadow ? 0 : 1
    border.color: edgeColor

    BoxShadow {
        z: -1
        anchors.fill: parent
        visible: glass.shadow
        radius: glass.radius
        surfaceColor: glass.surfaceColor
        borderWidth: 1
        borderColor: glass.edgeColor
        color: glass.level === "bar" ? Qt.rgba(Style.shadowWindow.r, Style.shadowWindow.g, Style.shadowWindow.b, Style.dark ? 0.35 : 0.14) : Style.shadowFlyout
        verticalOffset: glass.level === "bar" ? 16 : 30
        blur: 1.0
        blurMax: glass.level === "bar" ? 40 : 64
    }

    // The 1px inset highlight along the top of shadow-bar and shadow-flyout.
    Rectangle {
        visible: glass.topHighlight
        x: glass.radius
        width: parent.width - 2 * glass.radius
        y: 1
        height: 1
        color: Style.dark ? Qt.rgba(1, 1, 1, glass.level === "bar" ? 0.10 : 0.08) : Qt.rgba(1, 1, 1, 0.7)
    }
}
