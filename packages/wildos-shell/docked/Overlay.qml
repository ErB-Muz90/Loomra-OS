import QtQuick
import QtQuick.Window
import WildOS.UI as UI

// Over the whole screen while a window is carried or a gap is under the
// pointer: an outline where the window would land, a group's name following
// the pointer, and the grip on the gap. It never takes the pointer.
Window {
    id: root

    property var drawn: ({})

    readonly property bool outputOnly: true
    readonly property bool _q_showWithoutActivating: true
    readonly property color accent: UI.Style.systemAccent

    flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.BypassWindowManagerHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    color: "transparent"
    title: "Loomra OS docked overlay"

    Rectangle {
        id: preview
        readonly property var r: root.drawn.previewRect || ({ x: 0, y: 0, width: 0, height: 0 })
        x: r.x
        y: r.y
        width: r.width
        height: r.height
        radius: 9
        // The window or the windows beside it already show where it lands;
        // this only outlines it.
        color: Qt.alpha(root.accent, 0.1)
        border.width: 1.5
        border.color: root.accent
        readonly property bool shown: !!root.drawn.dragging && !!root.drawn.preview
        opacity: shown ? 1 : 0

        Behavior on x { enabled: preview.opacity > 0; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
        Behavior on y { enabled: preview.opacity > 0; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
        Behavior on width { enabled: preview.opacity > 0; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
        Behavior on height { enabled: preview.opacity > 0; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
        Behavior on opacity {
            NumberAnimation {
                duration: UI.Style.motionFast
                easing: preview.shown ? UI.Style.easeOut : ({ type: UI.Style.easeExit })
            }
        }
    }

    Rectangle {
        id: ghost
        readonly property point at: root.drawn.pointer || Qt.point(0, 0)
        x: at.x + 14
        y: at.y + 12
        visible: !!root.drawn.dragging && !!root.drawn.ghost
        height: 28
        width: ghostRow.implicitWidth + 20
        radius: 8
        color: UI.Style.glassMenu
        border.width: 1
        border.color: UI.Style.borderMenu

        Row {
            id: ghostRow
            anchors.left: parent.left
            anchors.leftMargin: 9
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Item {
                width: 15
                height: 15
                anchors.verticalCenter: parent.verticalCenter
                Image {
                    anchors.fill: parent
                    visible: !root.drawn.group
                    source: root.drawn.icon || ""
                    sourceSize: Qt.size(30, 30)
                }
                UI.Icon {
                    anchors.centerIn: parent
                    visible: !!root.drawn.group
                    name: "group-window"
                    size: 15
                    strokeWidth: 2.2
                    color: root.accent
                }
            }
            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                text: root.drawn.title || ""
                font.pixelSize: 12
                color: UI.Style.ink
                width: Math.min(implicitWidth, 260)
                elide: Text.ElideRight
            }
        }
    }

    // The model's grip: a short bar in the middle of the gap.
    Rectangle {
        readonly property var g: root.drawn.gripRect || ({ x: 0, y: 0, width: 0, height: 0 })
        readonly property bool upright: !!root.drawn.gripRow
        width: upright ? 3 : 44
        height: upright ? 44 : 3
        x: g.x + (g.width - width) / 2
        y: g.y + (g.height - height) / 2
        radius: 2
        color: "#ffffff"
        opacity: root.drawn.grip ? 0.7 : 0
        Behavior on opacity { NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
    }
}
