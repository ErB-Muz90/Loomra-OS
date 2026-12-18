pragma Singleton

import QtQuick
import org.kde.notificationmanager as NotificationManager
import org.wildos.edgewidgets

// The one copy of the latest notifications that every Notifications widget
// shows, newest first.
//
// The clock flyout's list lives inside plasmashell, which this app is not,
// so the widgets ask Plasma's notification server for a copy of each one
// through the watcher interface it offers (the lock screen does the same,
// LockNotifications.qml). The server forgets a copy when its pop-up times
// out, while the flyout keeps it, so the feed keeps its own list from the
// copies, with the same rules the flyout's list follows: apps and services
// left out of history in Settings are left out here, and low priority ones
// only when Settings keeps those.
//
// Plasma's WatchedNotificationsModel stays answering the server on D-Bus
// after the model itself is gone, and the next notification then lands on
// freed memory and takes the whole session helper down. So there is only
// ever one, here, made once and kept for as long as the widgets run; the
// widgets themselves come and go with the tray, edit mode and screens.
QtObject {
    id: feed

    // Kept for as long as the widgets run (the session); enough to fill a
    // card after one is opened and removed.
    readonly property int keepCount: 20

    // Newest first: notificationId, appName, iconName, desktopEntry,
    // summary, body, hasDefault, resident, time (ms).
    readonly property ListModel recent: ListModel {}

    readonly property NotificationManager.Settings settings: NotificationManager.Settings {
        live: true
    }

    readonly property NotificationManager.WatchedNotificationsModel watcher: NotificationManager.WatchedNotificationsModel {}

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

    // A click does what a click in the flyout does: the notification's own
    // action, else its app.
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

    readonly property Connections watching: Connections {
        target: feed.watcher

        function onRowsInserted(parent, first, last) {
            for (let row = first; row <= last; row++) {
                if (!feed.wanted(row)) {
                    continue;
                }
                const item = feed.entry(row);
                const at = feed.indexOf(item.notificationId);
                if (at >= 0) {
                    feed.recent.remove(at);
                }
                feed.recent.insert(0, item);
            }
            while (feed.recent.count > feed.keepCount) {
                feed.recent.remove(feed.recent.count - 1);
            }
        }

        // A chat or a download updates its notification in place.
        function onDataChanged(topLeft, bottomRight) {
            for (let row = topLeft.row; row <= bottomRight.row; row++) {
                const item = feed.entry(row);
                const at = feed.indexOf(item.notificationId);
                if (at >= 0) {
                    feed.recent.set(at, item);
                }
            }
        }
    }
}
