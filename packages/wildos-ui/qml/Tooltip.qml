import QtQuick
import QtQuick.Templates as T

// A hover label for icon-only buttons and anything else that needs a name:
// one line of 12px text in the menu glass with a small shadow, 400ms after
// the pointer stops (Windows' hover time), below the control. Once one has
// been up, the next one the pointer reaches within half a second shows at
// once with no fade, so a toolbar can be read along. From wildos-files Tip. Plasmoids use it in place of
// PlasmaCore.ToolTipArea, whose bold two-line Plasma tooltip is not the
// Windows look.
//
// It moves above the control when there is no room for it below. A control
// in a window too small to hold the label at all (the taskbar) sets
// `ownWindow`, and the label opens in a window of its own.
T.ToolTip {
    id: control

    property bool ownWindow: false
    // "auto", or "above" or "below" to keep it on one side whatever the room.
    property string side: "auto"
    property bool above: false
    // Shown straight after another tooltip, so it appears without a fade.
    property bool arrivedWarm: false

    function fitsBelow(): bool {
        if (!parent) {
            return true;
        }
        const need = implicitHeight + 6 + margins;
        // A label in its own window has the screen to fit in, any other the
        // window it is drawn in. Where it fits on neither side it stays below.
        const top = ownWindow ? parent.mapToGlobal(0, 0).y - parent.Screen.virtualY : parent.mapToItem(null, 0, 0).y;
        const room = ownWindow ? parent.Screen.height : parent.Window.height;
        return room - top - parent.height >= need || top < need;
    }

    // Positions are not bindable, so the room is measured each time it opens.
    onAboutToShow: {
        above = side === "above" || (side === "auto" && !fitsBelow());
        arrivedWarm = Style.tooltipWarm;
    }
    onAboutToHide: Style.tooltipClosed()

    popupType: ownWindow ? T.Popup.Window : T.Popup.Item
    delay: Style.tooltipWarm ? 0 : Style.tooltipDelay
    timeout: 6000
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: !parent ? 0 : above ? -implicitHeight - 6 : parent.height + 6
    margins: 6
    leftPadding: 10
    rightPadding: 10
    topPadding: 6
    bottomPadding: 6
    implicitWidth: Math.min(360, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    contentItem: Label {
        text: control.text
        size: 12
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        tipWhenTruncated: false
    }

    background: BoxShadow {
        radius: Style.radiusXs
        surfaceColor: Style.glassMenu
        borderWidth: 1
        borderColor: Style.borderMenu
        color: Style.shadowTooltip
        verticalOffset: Style.shadowTooltipOffset
        blur: 1.0
        blurMax: Style.shadowTooltipBlur
        ambientColor: Style.shadowAmbient
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: control.arrivedWarm ? 0 : Style.motionFast; easing: Style.easeDecelerate }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Math.round(Style.motionFast / 2); easing.type: Style.easeExit }
    }
}
