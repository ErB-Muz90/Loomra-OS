import QtQuick
import QtQuick.Templates as T

// The design's drop-down (Personalisation.dc "Centred", Settings.dc "Ask
// me first"): a 34px button with Button's fill and edge, radius 8, the
// choice in 14px and a 12px chevron. From wildos-settings DropDown, rebuilt
// on T.ComboBox so it gains what that one lacked: arrow keys and type to
// choose on the closed control, keyboard focus inside the list, and a list
// that opens upwards when the window has no room below (it used to be cut
// off at the window edge). The list uses the Menu glass and rows; the
// current choice has the Settings accent bar. As on Windows, the list
// opens with the current choice lying over the box where there is room,
// and opens out from it: the glass starts as that one row and grows up and
// down to its full size as it fades in.
//
// Give it `model: [{ value, text }]` (textRole "text", valueRole "value"
// are the defaults), read `currentValue`, and set the choice from the
// backend with `currentIndex: model.findIndex(o => o.value === backend.value)`.
// Not indexOfValue(): a binding doesn't see the list it searches, so it ran
// once before the list was loaded and left the box blank. An entry with
// `divider: true` has a hairline above it in the list, to group choices; it
// stays an ordinary choice for the keyboard.
//
// `accessibleName` says what the drop-down chooses ("Theme"); a screen
// reader then hears that and the current choice, not the choice alone. A
// drop-down on the right of a ListRow takes the row's title by itself.
T.ComboBox {
    id: control

    property string accessibleName
    property bool previewHover: false
    property bool previewFocus: false
    // "field" is the drop-down inside a form (FirstRegion.dc "Display
    // language"): 42px, the sunken field fill with the 0.16 edge and 14px
    // text, like a large TextField beside it.
    property string look: "button"
    readonly property bool field: look === "field"

    readonly property bool lit: (hovered || previewHover) && enabled
    readonly property real widest: {
        let w = 0;
        const n = delegateModel ? delegateModel.count : 0;
        for (let i = 0; i < n; ++i) {
            w = Math.max(w, metrics.advanceWidth(textAt(i)));
        }
        return w;
    }

    textRole: "text"
    valueRole: "value"
    implicitWidth: Math.max(120, Math.ceil(widest) + leftPadding + rightPadding)
    implicitHeight: Math.max(field ? Style.fieldHeightLarge : 34, implicitContentHeight + 14)
    leftPadding: 12
    rightPadding: 12 + 12 + 10
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    opacity: enabled ? 1 : Style.disabledOpacity
    Accessible.name: accessibleName.length > 0 ? qsTr("%1, %2").arg(accessibleName).arg(displayText) : displayText
    // pages often set their own Accessible.name, which hides the choice
    // above; the description keeps it readable to screen readers and Nora
    Accessible.description: displayText

    FontMetrics {
        id: metrics
        font.family: Style.fontFamily
        font.letterSpacing: Style.tracking(Style.fontBody)
        font.pixelSize: Style.fontBody
        font.weight: Style.weightSemiBold
    }

    background: Rectangle {
        radius: Style.radiusSm
        color: control.field ? Style.surfaceSunken
             : control.down || control.popup.visible ? Style.surfaceControlPressed : control.lit ? Style.surfaceHover : Style.surfaceControl
        border.width: control.field ? 1 : 0
        border.color: control.popup.visible ? Style.accentBorderStrong : Style.borderControl
        Behavior on color {
            ColorAnimation { duration: Style.hoverDuration }
        }

        ControlEdge {
            visible: !control.field
            radius: parent.radius
        }

        FocusRing {
            visible: control.visualFocus || control.previewFocus
            targetRadius: Style.radiusSm
        }
    }

    contentItem: Label {
        text: control.displayText
        size: 14
        color: control.field ? Style.inkField : control.down ? Style.inkPressed : Style.ink
    }

    indicator: Icon {
        x: control.width - width - 12
        y: (control.height - height) / 2
        name: "chevron-down"
        size: 12
        strokeWidth: 2.2
        rotation: control.popup.visible ? 180 : 0
        Behavior on rotation {
            NumberAnimation { duration: Style.motionFast; easing: Style.easeOut }
        }
    }

    delegate: T.ItemDelegate {
        id: option

        required property int index
        required property var model
        readonly property bool current: control.currentIndex === index
        readonly property bool divider: Array.isArray(control.model) && (control.model[index]?.divider ?? false)

        width: ListView.view ? ListView.view.width : implicitWidth
        implicitHeight: Math.max(Style.menuItemHeight, implicitContentHeight + 12) + topInset
        topInset: divider ? 9 : 0
        topPadding: topInset
        highlighted: control.highlightedIndex === index
        hoverEnabled: true
        padding: 0
        text: model[control.textRole] ?? ""
        Accessible.role: Accessible.ListItem
        Accessible.name: text
        Accessible.selected: current

        // As MenuSeparator draws it, in the gap above the row.
        Rectangle {
            visible: option.divider
            x: 8
            y: 4
            width: option.width - 16
            height: 1
            color: Style.tone(0.10)
        }

        background: Rectangle {
            radius: Style.radiusSm
            color: option.down ? Style.surfaceControlPressed : option.highlighted || option.hovered ? Style.surfaceHover : option.current ? Style.surfaceSelected : "transparent"

            Rectangle {
                visible: option.current
                x: 0
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 16
                radius: 2
                color: Style.accent
            }
        }

        contentItem: Label {
            leftPadding: 14
            text: option.text
            font.weight: option.current ? Style.weightSemiBold : Style.weightRegular
        }
    }

    popup: T.Popup {
        id: list

        property bool upwards: false
        // The current choice lies over the box, and where the list goes
        // for that, when the window has room for it there.
        property bool overBox: false
        property real overBoxY: 0
        // The part of the list shown while it opens, from the current
        // choice's row out to the whole list.
        property real shownTop: 0
        property real shownBottom: height
        property real rowTop: 0
        property real rowBottom: 0

        // Positions are not bindable, so the room below is measured each
        // time the list opens. Long lists, such as the hours of the day,
        // open at the choice.
        onAboutToShow: {
            const top = control.mapToItem(null, 0, 0).y;
            const below = control.Window.height - top - control.height;
            upwards = below < implicitHeight + 10 && top > below;
            view.positionViewAtIndex(Math.max(0, control.currentIndex), ListView.Center);
            const row = Style.menuItemHeight + view.spacing;
            const at = Math.max(0, control.currentIndex) * row - view.contentY + view.originY;
            rowTop = Math.max(0, Math.min(implicitHeight - Style.menuItemHeight, topPadding + at));
            rowBottom = rowTop + Style.menuItemHeight;
            overBoxY = Math.round(control.height / 2 - (rowTop + rowBottom) / 2);
            overBox = top + overBoxY >= margins && top + overBoxY + implicitHeight <= control.Window.height - margins;
        }

        y: overBox ? overBoxY : upwards ? -implicitHeight - 4 : control.height + 4
        x: control.width - width
        width: Math.max(control.width, Math.ceil(control.widest) + 14 + 24 + 12)
        implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 332)
        padding: 6
        margins: 6

        onOpened: {
            view.positionViewAtIndex(Math.max(0, control.currentIndex), ListView.Center);
            shownTop = 0;
            shownBottom = Qt.binding(() => list.height);
        }

        // Clipped to the shown part while the list opens; the rows stay
        // still and are uncovered around the choice.
        contentItem: Item {
            implicitHeight: view.implicitHeight
            implicitWidth: view.implicitWidth

            Item {
                y: Math.max(0, list.shownTop - list.topPadding)
                width: parent.width
                height: Math.max(0, Math.min(parent.height, list.shownBottom - list.topPadding) - y)
                clip: true

                ListView {
                    id: view
                    y: -parent.y
                    width: parent.width
                    height: list.availableHeight
                    implicitHeight: contentHeight
                    model: control.delegateModel
                    currentIndex: control.highlightedIndex
                    clip: true
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    T.ScrollBar.vertical: ScrollBar {}
                }
            }
        }

        background: Item {
            BoxShadow {
                y: list.shownTop
                width: parent.width
                height: list.shownBottom - list.shownTop
                radius: Style.radiusLg
                surfaceColor: Style.glassMenu
                borderWidth: 1
                borderColor: Style.borderMenu
                color: Style.shadowPopup
                verticalOffset: Style.shadowPopupOffset
                blur: 1.0
                blurMax: Style.shadowPopupBlur
                ambientColor: Style.shadowAmbient
            }
        }

        // With reduced motion the durations are 0, so it simply appears.
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Style.motionFast; easing: Style.easeDecelerate }
            NumberAnimation { target: list; property: "shownTop"; from: list.rowTop; to: 0; duration: Style.motionNormal; easing: Style.easeDecelerate }
            NumberAnimation { target: list; property: "shownBottom"; from: list.rowBottom; to: list.height; duration: Style.motionNormal; easing: Style.easeDecelerate }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Style.motionFaster; easing: Style.easeAccelerate }
        }
    }
}
