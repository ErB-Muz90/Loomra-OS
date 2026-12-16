import QtQuick
import WildOS.Mail
import WildOS.UI as UI

// The rail down the left of Mail, Calendar, People and Tasks
// (MailMicrosoft.dc, CalendarMicrosoft.dc, MailPeople.dc, MailTasks.dc):
// each is a tab of the same window, and right-clicking Calendar opens it in
// a window of its own. The one open has the neutral selected fill and an
// accent bar, as WinUI's navigation does.
Rectangle {
    id: rail

    property string current: "mail"
    property bool squareCorner: false

    signal picked(string app)
    // Messages dropped on Calendar or Tasks, to become an event or a task,
    // as dragging mail onto them does in Outlook.
    signal messagesDropped(string app, var keys)

    implicitWidth: 60
    color: UI.Style.shade(0.30, 0.04)
    bottomLeftRadius: squareCorner ? 0 : UI.Style.windowRadius - 1

    Column {
        x: 4
        y: 8
        spacing: 4

        Repeater {
            model: [
                { id: "mail", name: qsTr("Mail"), icon: "mail" },
                { id: "calendar", name: qsTr("Calendar"), icon: "calendar" },
                { id: "people", name: qsTr("People"), icon: "people" },
                { id: "tasks", name: qsTr("Tasks"), icon: "tasks" }
            ]
            delegate: Rectangle {
                id: item
                required property var modelData
                readonly property bool active: rail.current === modelData.id
                width: 52
                height: 52
                radius: UI.Style.radiusSm
                // Fades in on hover and clears at once, so moving along a list
                // never lights two items. It comes before the colour so it sees
                // the change in hover first.
                Behavior on color {
                    enabled: mouse.containsMouse && !item.active
                    ColorAnimation { duration: UI.Style.rowHoverDuration }
                }
                // Hover is neutral and fainter than the app open.
                readonly property color hoverFill: UI.Style.contrast ? UI.Style.surfaceHover : UI.Style.layer(0.04, false, 0.03)
                color: active || drop.containsDrag ? UI.Style.surfaceSelected : mouse.containsMouse ? hoverFill : Qt.alpha(hoverFill, 0)
                border.width: drop.containsDrag ? 1 : 0
                border.color: UI.Style.accent
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.name
                Accessible.selected: active
                activeFocusOnTab: true
                Keys.onPressed: function (event) {
                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                        if (!item.active) {
                            rail.picked(modelData.id);
                        }
                    } else if (modelData.id === "calendar" && (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)))) {
                        railMenu.app = modelData.id;
                        railMenu.popup(item, item.width + 4, 0);
                    } else {
                        return;
                    }
                    event.accepted = true;
                }

                UI.FocusRing {
                    visible: item.activeFocus
                    anchors.margins: 0
                    targetRadius: item.radius - 4
                }

                Rectangle {
                    visible: item.active
                    x: 0
                    y: 10
                    width: 3
                    height: 32
                    radius: 2
                    color: UI.Style.accent
                }
                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    MailIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: item.modelData.icon
                        size: 19
                        color: item.active ? UI.Style.iconInk : UI.Style.iconMuted
                    }
                    // Longer names (Greek, Finnish, Dutch) are drawn smaller
                    // to stay inside the button, and only cut short past that.
                    UI.Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: item.width - 4
                        horizontalAlignment: Text.AlignHCenter
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: UI.Style.px(8)
                        text: item.modelData.name
                        size: 10
                        font.weight: item.active ? UI.Style.weightSemiBold : UI.Style.weightRegular
                        color: item.active ? UI.Style.ink : UI.Style.inkMuted
                    }
                }
                DropArea {
                    id: drop
                    anchors.fill: parent
                    enabled: item.modelData.id === "calendar" || item.modelData.id === "tasks"
                    keys: ["wildos-mail-messages"]
                    onDropped: function (event) {
                        const keys = event.source.keys || [];
                        if (keys.length > 0) {
                            rail.messagesDropped(item.modelData.id, keys);
                            event.accept();
                        }
                    }
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: item.active ? Qt.ArrowCursor : Qt.PointingHandCursor
                    onClicked: function (event) {
                        if (event.button === Qt.RightButton && item.modelData.id === "calendar") {
                            railMenu.app = item.modelData.id;
                            railMenu.popup();
                        } else if (!item.active) {
                            rail.picked(item.modelData.id);
                        }
                    }
                }
            }
        }
    }

    UI.Menu {
        id: railMenu
        property string app
        entries: [
            { text: qsTr("Open in new window"), icon: "external", run: () => Apps.openWindow(railMenu.app) }
        ]
    }
}
