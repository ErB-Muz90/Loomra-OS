pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.kde.notificationmanager as NotificationManager
import org.wildos.edgewidgets

// The latest notifications, newest first: the app's icon and name, what it
// said and when (model .w-notif); three in a card, two in the strip.
//
// The clock flyout's list lives inside plasmashell, which this app is not,
// so the widget asks Plasma's notification server for a copy of each one
// through the watcher interface it offers (the lock screen does the same,
// LockNotifications.qml). The server forgets a copy when its pop-up times
// out, while the flyout keeps it, so the widget keeps its own list from the
// copies, with the same rules the flyout's list follows: apps and services
// left out of history in Settings are left out here, and low priority ones
// only when Settings keeps those. A click does what a click in the flyout
// does: the notification's own action, else its app.
EdgeWidget {
    id: widget

    readonly property int most: strip ? 2 : 3
    // Kept for as long as the widgets run (the session); enough to fill a
    // card after one is opened and removed.
    readonly property int keepCount: 20

    title: qsTr("Notifications")
    iconName: "bell"
    stripWidth: 270
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property date now: new Date()

    NotificationManager.Settings {
        id: settings
        live: true
    }

    NotificationManager.WatchedNotificationsModel {
        id: watcher
    }

    // Newest first: notificationId, appName, iconName, desktopEntry,
    // summary, body, hasDefault, resident, time (ms).
    ListModel {
        id: recent
    }

    function role(row: int, name: string): var {
        return watcher.data(watcher.index(row, 0), NotificationManager.Notifications[name]);
    }

    function wanted(row: int): bool {
        const urgency = role(row, "UrgencyRole");
        if (urgency === NotificationManager.Notifications.LowUrgency && !settings.lowPriorityHistory) {
            return false;
        }
        const entry = String(role(row, "DesktopEntryRole") || "");
        const service = String(role(row, "NotifyRcNameRole") || "");
        return !(entry.length > 0 && settings.historyBlacklistedApplications.indexOf(entry) >= 0)
            && !(service.length > 0 && settings.historyBlacklistedServices.indexOf(service) >= 0);
    }

    function entry(row: int): var {
        const created = role(row, "UpdatedRole") || role(row, "CreatedRole");
        const summary = String(role(row, "SummaryRole") || "");
        const body = String(role(row, "BodyRole") || "").replace(/<[^>]*>/g, "").replace(/\s+/g, " ").trim();
        return {
            notificationId: role(row, "IdRole"),
            appName: String(role(row, "ApplicationNameRole") || ""),
            iconName: String(role(row, "ApplicationIconNameRole") || role(row, "DesktopEntryRole") || role(row, "IconNameRole") || "preferences-desktop-notification-bell"),
            desktopEntry: String(role(row, "DesktopEntryRole") || ""),
            summary: summary,
            body: body,
            hasDefault: role(row, "HasDefaultActionRole") === true,
            resident: role(row, "ResidentRole") === true,
            time: created ? created.getTime() : Date.now()
        };
    }

    function indexOf(id: var): int {
        for (let i = 0; i < recent.count; i++) {
            if (recent.get(i).notificationId === id) {
                return i;
            }
        }
        return -1;
    }

    Connections {
        target: watcher

        function onRowsInserted(parent, first, last) {
            for (let row = first; row <= last; row++) {
                if (!widget.wanted(row)) {
                    continue;
                }
                const item = widget.entry(row);
                const at = widget.indexOf(item.notificationId);
                if (at >= 0) {
                    recent.remove(at);
                }
                recent.insert(0, item);
            }
            while (recent.count > widget.keepCount) {
                recent.remove(recent.count - 1);
            }
            widget.now = new Date();
        }

        // A chat or a download updates its notification in place.
        function onDataChanged(topLeft, bottomRight) {
            for (let row = topLeft.row; row <= bottomRight.row; row++) {
                const item = widget.entry(row);
                const at = widget.indexOf(item.notificationId);
                if (at >= 0) {
                    recent.set(at, item);
                }
            }
        }
    }

    function activate(index: int): void {
        const item = recent.get(index);
        const behaviour = item.resident ? NotificationManager.Notifications.None : NotificationManager.Notifications.Close;
        if (item.hasDefault) {
            watcher.invokeDefaultAction(item.notificationId, behaviour);
        } else if (item.desktopEntry.length > 0) {
            // Nothing of its own to open (it timed out, or its app has
            // closed since): its app instead, as the flyout does.
            AppsLauncher.openApp(item.desktopEntry);
            if (!item.resident) {
                watcher.close(item.notificationId);
            }
        } else {
            return;
        }
        if (!item.resident) {
            recent.remove(index);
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
        running: recent.count > 0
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
            visible: recent.count === 0
            width: parent.width
            size: 12.5
            color: UI.Style.inkMuted
            text: qsTr("No new notifications")
        }

        Repeater {
            model: recent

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
                    onClicked: widget.activate(line.index)
                }
            }
        }
    }
}
