import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// A card that opens to show more underneath, as WinUI's Expander: a header
// row (icon, title, description, anything in `trailing`) with a chevron on
// the right that turns as it opens, and the content below. As on Windows
// the card takes its full height at once and the content slides down out
// from under the header while it fades in, so nothing is laid out again on
// every frame; closing slides it back up first. With reduced motion it
// simply opens and closes.
//
//     UI.Expander {
//         title: qsTr("Advanced")
//         description: qsTr("Proxy and metered connection")
//         UI.Toggle { ... }
//     }
//
// Click, Space or Enter on the header opens and closes it, and `toggled`
// says it was the person who did.
Item {
    id: control

    property string title
    property string description
    property string iconName
    property bool expanded: false
    property real radius: Style.radiusPanel
    property real contentPadding: 16
    property bool previewHover: false
    default property alias content: body.data
    property alias trailing: trailingRow.data
    readonly property alias headerItem: header

    signal toggled()

    // Stays true while the content slides away, so the card keeps its
    // height until the content is gone.
    property bool open: false
    readonly property real bodyHeight: body.implicitHeight + 2 * contentPadding

    implicitWidth: 360
    implicitHeight: header.height + (open ? 1 + bodyHeight : 0)

    function play(animated: bool): void {
        opening.stop();
        closing.stop();
        if (expanded) {
            open = true;
            if (animated) {
                slide.y = -bodyHeight;
                body.opacity = 0;
                opening.start();
            } else {
                slide.y = 0;
                body.opacity = 1;
            }
        } else if (animated && open) {
            closing.start();
        } else {
            open = false;
        }
    }
    onExpandedChanged: play(visible && Window.window !== null && Window.window.visible)
    Component.onCompleted: play(false)

    ParallelAnimation {
        id: opening
        NumberAnimation { target: slide; property: "y"; to: 0; duration: Style.motionNormal; easing: Style.easeOut }
        NumberAnimation { target: body; property: "opacity"; to: 1; duration: Style.motionNormal; easing: Style.easeOut }
    }
    SequentialAnimation {
        id: closing
        ParallelAnimation {
            NumberAnimation { target: slide; property: "y"; to: -control.bodyHeight; duration: Style.motionFast; easing.type: Style.easeExit }
            NumberAnimation { target: body; property: "opacity"; to: 0; duration: Style.motionFast; easing.type: Style.easeExit }
        }
        PropertyAction { target: control; property: "open"; value: false }
    }

    Rectangle {
        anchors.fill: parent
        radius: control.radius
        color: Style.surfaceRaised
        border.width: 1
        border.color: Style.borderSubtle
    }

    T.AbstractButton {
        id: header

        readonly property bool lit: (hovered || control.previewHover) && enabled

        width: parent.width
        height: Math.max(control.description.length > 0 ? 62 : 48, texts.implicitHeight + 20)
        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.role: Accessible.Button
        Accessible.name: control.title
        Accessible.description: control.description
        Accessible.checkable: true
        Accessible.checked: control.expanded

        onClicked: {
            control.expanded = !control.expanded;
            control.toggled();
        }
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()

        background: Rectangle {
            radius: control.radius
            bottomLeftRadius: control.open ? 0 : control.radius
            bottomRightRadius: control.open ? 0 : control.radius
            // Fades both ways in Fluent's 83ms, short enough that moving along
            // a list never shows two lit items.
            Behavior on color {
                ColorAnimation { duration: Style.hoverDuration }
            }
            color: header.down ? Style.surfaceControlPressed : header.lit ? Style.surfaceHover : Style.surfaceHoverClear

            FocusRing {
                visible: header.visualFocus
                anchors.margins: 2
                targetRadius: Math.max(control.radius - 2, 4)
            }
        }

        contentItem: RowLayout {
            spacing: 16

            Item {
                Layout.leftMargin: 18 - parent.spacing
                Layout.preferredWidth: 0
            }

            Icon {
                visible: control.iconName.length > 0
                name: control.iconName
                size: 20
            }

            ColumnLayout {
                id: texts
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: control.title
                    size: 14
                }

                Label {
                    Layout.fillWidth: true
                    visible: control.description.length > 0
                    text: control.description
                    size: 12
                    color: Style.inkMuted
                    wrapMode: Text.Wrap
                }
            }

            Row {
                id: trailingRow
                visible: children.length > 0
                Layout.alignment: Qt.AlignVCenter
                spacing: 12
            }

            Icon {
                Layout.rightMargin: 18
                name: "chevron-down"
                size: 12
                strokeWidth: 2.2
                rotation: control.expanded ? 180 : 0
                Behavior on rotation {
                    NumberAnimation { duration: Style.motionNormal; easing: Style.easeOut }
                }
            }
        }
    }

    Rectangle {
        visible: control.open
        y: header.height
        width: parent.width
        height: 1
        color: Style.divider
    }

    // The content's window: what slides above it is hidden under the
    // header.
    Item {
        visible: control.open
        y: header.height + 1
        width: parent.width
        height: control.bodyHeight
        clip: true

        ColumnLayout {
            id: body
            x: control.contentPadding
            y: control.contentPadding
            width: parent.width - 2 * control.contentPadding
            spacing: 8
            transform: Translate {
                id: slide
            }
        }
    }
}
