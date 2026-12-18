pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// The latest notifications, newest first: the app's icon and name, what it
// said and when (model .w-notif); three in a card, two in the strip. The
// list itself is NotificationFeed's, shared by every copy of the widget.
EdgeWidget {
    id: widget

    readonly property int most: strip ? 2 : 3
    readonly property ListModel recent: NotificationFeed.recent

    title: qsTr("Notifications")
    iconName: "bell"
    stripWidth: 270
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property date now: new Date()

    Connections {
        target: widget.recent

        function onCountChanged() {
            widget.now = new Date();
        }
    }

    // The flyout's words for how long ago (NotificationItem.ago).
    function ago(time: real): string {
        const minutes = Math.floor((now.getTime() - time) / 60000);
        if (minutes < 1) {
            return qsTr("now");
        }
        if (minutes < 60) {
            return qsTr("%1 min").arg(minutes);
        }
        const then = new Date(time);
        if (then.toDateString() === now.toDateString()) {
            return Qt.locale(UI.RegionFormat.time).toString(then, UI.TimeFormat.shortFormat);
        }
        return Qt.locale(UI.RegionFormat.time).toString(then, Locale.ShortFormat);
    }

    // "2 min" moves on with the minute; it is text, so it ticks whatever
    // `animate` says, but only while there is something to label.
    Timer {
        running: widget.recent.count > 0
        repeat: true
        interval: 60000
        onTriggered: widget.now = new Date()
    }
    onAnimateChanged: {
        if (animate) {
            now = new Date();
        }
    }

    Column {
        id: column
        width: parent.width
        spacing: widget.spacing

        EdgeHeading {
            width: parent.width
            text: widget.title
            iconName: widget.iconName
        }

        UI.Label {
            visible: widget.recent.count === 0
            width: parent.width
            size: 12.5
            color: UI.Style.inkMuted
            text: qsTr("No new notifications")
        }

        Repeater {
            model: widget.recent

            Item {
                id: line
                required property int index
                required property string appName
                required property string iconName
                required property string summary
                required property string body
                required property real time
                visible: index < widget.most
                width: column.width
                height: visible ? Math.max(18, name.implicitHeight) : 0

                UI.ThemeIcon {
                    id: icon
                    anchors.verticalCenter: parent.verticalCenter
                    width: 18
                    height: 18
                    name: line.iconName
                    fallback: "preferences-desktop-notification-bell"
                }

                UI.Label {
                    id: name
                    anchors.left: icon.right
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, line.width * 0.4)
                    size: 12.5
                    font.weight: UI.Style.weightMedium
                    text: line.appName.length > 0 ? line.appName : line.summary
                }

                UI.Label {
                    anchors.left: name.right
                    anchors.leftMargin: 8
                    anchors.right: when.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12.5
                    color: UI.Style.inkMuted
                    text: line.appName.length > 0 && line.summary.length > 0 && line.summary !== line.appName ? line.summary : line.body
                }

                UI.Label {
                    id: when
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12.5
                    color: UI.Style.inkMuted
                    font.features: { "tnum": 1 }
                    text: widget.ago(line.time)
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !widget.editing
                    cursorShape: Qt.PointingHandCursor
                    onClicked: NotificationFeed.activate(line.index)
                }
            }
        }
    }
}
