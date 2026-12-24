import QtQuick
import QtQuick.Window
import WildOS.UI as UI

// One tab row of docked windows: its tabs, the buttons at its right (group,
// fill the screen, float) and, for a group, the pane its windows are drawn in at reduced size
// (KWin draws them there). Sizes are the working model's: a 32 px row,
// 27 px tabs up to 150 px wide, 24 px tool buttons.
Window {
    id: root

    property QtObject controller: null
    property string stackId
    property string level
    property var model: ({})

    readonly property var tabs: model.tabs || []
    readonly property string kind: model.kind || "app"
    readonly property int rowHeight: 32
    readonly property int radius: 10
    // The active tab is the app's own window surface and the row a step
    // darker, as the model draws them, so the tab reads as part of its
    // window.
    readonly property color tabColour: UI.Style.windowOpaque
    readonly property color rowColour: Qt.darker(tabColour, UI.Style.dark ? 1.3 : 1.07)
    readonly property color accent: UI.Style.systemAccent

    flags: Qt.FramelessWindowHint | Qt.BypassWindowManagerHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    title: "Loomra OS docked tab row"

    readonly property bool _q_showWithoutActivating: true

    // The whole stack's outline and corners; the app's own window covers
    // the body of an app row.
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.kind === "group" ? UI.Style.ground : root.kind === "app" ? "transparent" : root.tabColour
        border.width: 1
        border.color: UI.Style.windowEdge
        visible: root.kind !== "app"
    }

    Item {
        id: row
        width: parent.width
        height: root.rowHeight

        Rectangle {
            anchors.fill: parent
            radius: root.radius
            color: root.rowColour
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: root.radius
            color: root.rowColour
        }

        Row {
            id: tabStrip
            x: 4
            anchors.bottom: parent.bottom
            spacing: 2

            readonly property real room: row.width - 8 - tools.width - 6
            readonly property real tabWidth: Math.max(0, Math.min(150, (room - spacing * (root.tabs.length - 1)) / Math.max(1, root.tabs.length)))

            Repeater {
                model: root.tabs

                delegate: Item {
                    id: tab

                    required property var modelData
                    readonly property bool current: modelData.id === root.model.active
                    readonly property bool hovered: tabArea.containsMouse

                    width: tabStrip.tabWidth
                    height: 27

                    Rectangle {
                        anchors.fill: parent
                        radius: 7
                        color: tab.current ? root.tabColour : tab.hovered ? UI.Style.surfaceHover : "transparent"
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 7
                            color: parent.color
                        }
                    }

                    MouseArea {
                        id: tabArea
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        property point pressAt
                        property bool carried: false

                        onPressed: mouse => {
                            pressAt = Qt.point(mouse.x, mouse.y);
                            carried = false;
                            root.controller.useRow(root.stackId);
                        }
                        onPositionChanged: mouse => {
                            if (!pressed || carried || !(mouse.buttons & Qt.LeftButton)) {
                                return;
                            }
                            if (Math.hypot(mouse.x - pressAt.x, mouse.y - pressAt.y) > 5) {
                                carried = true;
                                root.controller.beginDrag(tab.modelData.id);
                                // KWin carries it from here; this row lets go.
                                enabled = false;
                                Qt.callLater(() => tabArea.enabled = true);
                            }
                        }
                        onDoubleClicked: mouse => {
                            if (mouse.button === Qt.LeftButton) {
                                root.controller.toggleAlone(root.stackId);
                            }
                        }
                        onClicked: mouse => {
                            if (carried) {
                                return;
                            }
                            if (mouse.button === Qt.MiddleButton) {
                                root.controller.closeTab(tab.modelData.id);
                            } else {
                                root.controller.activateTab(tab.modelData.id);
                            }
                        }
                    }

                    Row {
                        anchors.left: parent.left
                        anchors.leftMargin: 9
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        Item {
                            width: 15
                            height: 15
                            anchors.verticalCenter: parent.verticalCenter
                            Image {
                                anchors.fill: parent
                                visible: !tab.modelData.group
                                source: tab.modelData.icon || ""
                                sourceSize: Qt.size(30, 30)
                                smooth: true
                            }
                            UI.Icon {
                                anchors.centerIn: parent
                                visible: tab.modelData.group
                                name: "group-window"
                                size: 15
                                strokeWidth: 2.2
                                color: root.accent
                            }
                        }

                        UI.Label {
                            width: parent.width - 15 - 18 - parent.spacing * 2
                            anchors.verticalCenter: parent.verticalCenter
                            text: tab.modelData.title
                            elide: Text.ElideRight
                            font.pixelSize: 12
                            color: tab.current ? UI.Style.ink : UI.Style.inkMuted
                        }

                        Rectangle {
                            id: close
                            width: 18
                            height: 18
                            radius: 5
                            anchors.verticalCenter: parent.verticalCenter
                            color: closeArea.containsMouse ? UI.Style.surfacePressed : "transparent"
                            opacity: closeArea.containsMouse ? 1 : tab.current || tab.hovered ? 0.55 : 0

                            UI.Icon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 10
                                color: UI.Style.ink
                            }
                            MouseArea {
                                id: closeArea
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.controller.closeTab(tab.modelData.id)
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Close")
                        }
                    }
                }
            }
        }

        Row {
            id: tools
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            visible: root.tabs.length > 0

            ToolButton {
                visible: root.kind === "group"
                icon: "ungroup"
                label: qsTr("Ungroup")
                onActivated: root.controller.ungroupRow(root.stackId)
            }
            ToolButton {
                icon: "group"
                label: qsTr("Group these windows")
                onActivated: root.controller.groupRow(root.stackId)
            }
            ToolButton {
                visible: root.kind === "app"
                icon: root.model.alone ? "win-restore" : "win-maximise"
                label: root.model.alone ? qsTr("Back beside the others") : qsTr("Fill the screen")
                onActivated: root.controller.toggleAlone(root.stackId)
            }
            ToolButton {
                visible: root.kind === "app"
                icon: "external"
                label: qsTr("Float this window")
                onActivated: root.controller.floatEntry(root.model.active)
            }
        }
    }

    // A double click on the row's empty part fills the screen with this
    // row, as on a title bar; again puts it back.
    MouseArea {
        z: -1
        width: parent.width
        height: root.rowHeight
        visible: root.kind === "app"
        acceptedButtons: Qt.LeftButton
        onDoubleClicked: root.controller.toggleAlone(root.stackId)
    }

    component ToolButton: Rectangle {
        id: button

        property string icon
        property string label
        signal activated

        width: 24
        height: 24
        radius: 6
        color: buttonArea.containsMouse ? UI.Style.surfaceHover : "transparent"

        UI.Icon {
            anchors.centerIn: parent
            name: button.icon
            size: 14
            strokeWidth: 2.2
            color: buttonArea.containsMouse ? UI.Style.ink : UI.Style.iconMuted
        }
        MouseArea {
            id: buttonArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: button.activated()
        }
        UI.Tooltip {
            visible: buttonArea.containsMouse
            text: button.label
            ownWindow: true
        }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    // A group's pane: clicking it steps in.
    MouseArea {
        id: pane
        anchors.fill: parent
        anchors.topMargin: root.rowHeight
        visible: root.kind === "group"
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.controller.stepIntoRow(root.stackId)

        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: root.radius - 1
            color: "transparent"
            border.width: 1.5
            border.color: root.accent
            opacity: pane.containsMouse ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: UI.Style.hoverDuration
                    easing: UI.Style.easeOut
                }
            }
        }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Step into %1").arg(root.model.activeTitle || "")
    }

    UI.Label {
        anchors.fill: parent
        anchors.topMargin: root.rowHeight
        anchors.margins: 20
        visible: root.kind === "empty"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
        text: qsTr("Nothing here yet. Open an app from the taskbar, or drag a window in.")
        color: UI.Style.inkMuted
    }
}
