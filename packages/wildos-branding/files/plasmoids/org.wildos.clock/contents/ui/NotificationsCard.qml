pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kitemmodels as KItemModels
import org.kde.notificationmanager as NotificationManager
import WildOS.UI as UI

// The design's notifications card: a "Notifications" heading with "Clear
// all", then the notifications 10 px apart, grouped under the app that sent
// them as Windows groups them: the app with the newest notification first,
// and each app's own newest first. It scrolls when there are more than the
// screen has room for. A right click on one offers to turn that app's
// notifications off.
ColumnLayout {
    id: card

    required property var clock
    property real maxHeight: 600
    property real now: Date.now()

    readonly property var history: clock.history
    // Counted on the sorted copy: Plasma's model does not always announce
    // its count changing, and after Clear all the card stayed on "You're
    // all caught up" with a new notification behind it.
    readonly property bool empty: newestFirst.count === 0

    // Newest at the top. Plasma's model keeps arrival order here, so the
    // card sorts by the time each notification was sent.
    KItemModels.KSortFilterProxyModel {
        id: newestFirst
        sourceModel: card.history
        sortRoleName: "created"
        sortOrder: Qt.DescendingOrder
    }

    // The name of the app behind a row of the sorted list.
    function appAt(index: var): string {
        return String(newestFirst.data(index, NotificationManager.Notifications.ApplicationNameRole) || "");
    }

    // The apps with notifications, in the order their newest arrived.
    property var apps: []

    function regroup(): void {
        let names = [];
        try {
            const rows = newestFirst.rowCount();
            for (let row = 0; row < rows; row++) {
                const name = appAt(newestFirst.index(row, 0));
                if (names.indexOf(name) < 0) {
                    names.push(name);
                }
            }
        } catch (error) {
            // Notifications that cannot be grouped are still listed, under
            // one group with no heading.
            console.warn("Notifications are not grouped:", error);
            names = [""];
        }
        if (names.length !== apps.length || names.some((name, i) => name !== apps[i])) {
            apps = names;
        }
    }

    Connections {
        target: newestFirst
        function onRowsInserted() { regroupTimer.restart(); }
        function onRowsRemoved() { regroupTimer.restart(); }
        function onRowsMoved() { regroupTimer.restart(); }
        function onLayoutChanged() { regroupTimer.restart(); }
        function onModelReset() { regroupTimer.restart(); }
    }

    // Notifications come and go in bursts; one pass covers each burst.
    Timer {
        id: regroupTimer
        interval: 0
        onTriggered: card.regroup()
    }

    Component.onCompleted: {
        regroup();
        Qt.callLater(() => card.ready = true);
    }

    // When each notification was first listed, by id. A notification from
    // an app that moves to the top has its group made again by regroup a
    // moment after it arrived; its row starts its arrival over then, and
    // rows made again later do not play it at all.
    property var seen: ({})
    property bool ready: false

    function arrived(id: int): bool {
        if (seen[id] === undefined) {
            seen[id] = ready ? Date.now() : 0;
        }
        return Date.now() - seen[id] < 150;
    }

    // Clear all, as on Windows: the notifications slide away one after
    // another from the top, then the list is emptied and the card eases
    // down to the empty state in one movement. Running jobs stay, and with
    // any left the rows that went close up instead.
    property bool clearing: false

    function clearAnimated(): void {
        if (clearing) {
            return;
        }
        const leaving = [];
        for (let g = 0; g < groups.count; g++) {
            const group = groups.itemAt(g);
            for (let i = 0; group && i < group.items.count; i++) {
                const entry = group.items.itemAt(i);
                if (entry && !entry.runningJob) {
                    leaving.push(entry);
                }
            }
        }
        if (leaving.length === 0) {
            card.clock.clearAll();
            return;
        }
        clearing = true;
        let left = leaving.length;
        const emptying = leaving.length === history.count;
        leaving.forEach((entry, i) => entry.leave(Math.min(i, 8) * 30, !emptying, () => {
            if (--left === 0) {
                card.clock.clearAll();
                card.clearing = false;
            }
        }));
    }

    // Every button in reading order, for the flyout's keyboard focus.
    function stops(): var {
        if (card.empty) {
            return [dndButton, settingsLink];
        }
        let result = clearAll.visible ? [clearAll] : [];
        for (let g = 0; g < groups.count; g++) {
            const group = groups.itemAt(g);
            if (!group) {
                continue;
            }
            for (let i = 0; i < group.items.count; i++) {
                const item = group.items.itemAt(i);
                if (item) {
                    result = result.concat(item.stops());
                }
            }
        }
        return result;
    }

    // The right-click menu of one notification. It is drawn inside the
    // card: a menu in a window of its own would take the keyboard from the
    // flyout, which closes when it loses it.
    function showMenu(item: var, x: real, y: real): void {
        menu.entries = card.clock.notificationMenu(item.n);
        const point = item.mapToItem(card, x, y);
        menu.x = Math.round(point.x);
        menu.y = Math.round(point.y);
        menu.open();
    }

    // The card's window never has the keyboard, so the flyout hands the
    // menu its keys while it is open.
    function menuKey(key: int): bool {
        if (!menu.visible) {
            return false;
        }
        switch (key) {
        case Qt.Key_Down:
        case Qt.Key_Tab:
            menu.currentIndex = (menu.currentIndex + 1) % menu.count;
            break;
        case Qt.Key_Up:
        case Qt.Key_Backtab:
            menu.currentIndex = (Math.max(menu.currentIndex, 0) + menu.count - 1) % menu.count;
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space: {
            const row = menu.itemAt(menu.currentIndex);
            menu.dismiss();
            if (row) {
                row.triggered();
            }
            break;
        }
        case Qt.Key_Escape:
            menu.dismiss();
            break;
        }
        return true;
    }

    UI.Menu {
        id: menu
        minimumWidth: 220
        maximumWidth: 320
    }

    Connections {
        target: card.clock
        function onExpandedChanged() {
            if (!card.clock.expanded) {
                menu.dismiss();
            }
        }
    }

    // Scrolls the list so the keyboard's button is in view.
    function reveal(button: Item): void {
        let inside = button;
        while (inside && inside !== column) {
            inside = inside.parent;
        }
        if (!inside || !scroller.interactive) {
            return;
        }
        const top = button.mapToItem(column, 0, 0).y;
        const bottom = top + button.height;
        if (top < scroller.contentY) {
            scroller.contentY = Math.max(0, top - 8);
        } else if (bottom > scroller.contentY + scroller.height) {
            scroller.contentY = Math.min(scroller.contentHeight - scroller.height, bottom - scroller.height + 8);
        }
    }

    spacing: 10

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 4
        Layout.rightMargin: 4
        spacing: 8

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("Notifications")
            // The empty card is EmptyStates.dc's (15 px); the list is
            // Flyouts.dc's (14 px).
            size: card.empty ? 15 : 14
            font.weight: UI.Style.weightSemiBold
            Accessible.role: Accessible.Heading
        }

        // EmptyStates.dc: with nothing to clear, the corner holds do not
        // disturb instead, quiet until it is on.
        CardButton {
            id: dndButton
            visible: card.empty
            Layout.preferredWidth: dndLabel.implicitWidth + 12
            Layout.preferredHeight: 20
            Layout.rightMargin: -6
            fillHeight: 24
            radius: 6
            hoverColor: "transparent"
            accessibleName: card.clock.doNotDisturb ? qsTr("Turn off do not disturb") : qsTr("Turn on do not disturb")
            Accessible.role: Accessible.CheckBox
            Accessible.checked: card.clock.doNotDisturb
            onClicked: card.clock.setDoNotDisturb(!card.clock.doNotDisturb)

            UI.Label {
                id: dndLabel
                anchors.centerIn: parent
                text: card.clock.doNotDisturb ? qsTr("Do not disturb is on") : qsTr("Do not disturb")
                color: card.clock.doNotDisturb ? UI.Style.accentText : UI.Style.inkSubtle
                font.underline: dndButton.hovered
            }

            MouseArea {
                anchors.centerIn: parent
                width: parent.width
                height: 44
                onClicked: dndButton.activate()
            }
        }

        CardButton {
            id: clearAll
            visible: !card.empty
            Layout.preferredWidth: clearLabel.implicitWidth + 12
            Layout.preferredHeight: 20
            Layout.rightMargin: -6
            fillHeight: 24
            radius: 6
            hoverColor: "transparent"
            accessibleName: qsTr("Clear all notifications")
            onClicked: card.clearAnimated()

            UI.Label {
                id: clearLabel
                anchors.centerIn: parent
                text: qsTr("Clear all")
                size: 12
                color: UI.Style.accentText
                font.underline: clearAll.hovered
            }

            // A finger-sized target around the short link.
            MouseArea {
                anchors.centerIn: parent
                width: parent.width
                height: 44
                onClicked: clearAll.activate()
            }
        }
    }

    // The list, or the empty state in its place. Swapping one for the other
    // (Clear all, the last notification closed, the first one arriving)
    // would change the card's size at once; instead the body eases from the
    // old height to the new, and the card's window follows it. The new height
    // is followed as it settles, since the list regroups a moment after a
    // notification arrives.
    Item {
        id: body
        Layout.fillWidth: true
        Layout.preferredHeight: swap.running ? from + (natural - from) * progress : natural
        clip: swap.running

        readonly property real natural: card.empty
            ? emptyState.y + emptyState.implicitHeight + 2
            : scroller.natural
        property real from: 0
        property real progress: 1

        NumberAnimation {
            id: swap
            target: body
            property: "progress"
            from: 0
            to: 1
            duration: UI.Style.motionNormal
            easing: UI.Style.easeOut
        }

        Connections {
            target: card
            function onEmptyChanged() {
                if (!card.clock.expanded) {
                    return;
                }
                body.from = body.height;
                swap.restart();
            }
        }

        Flickable {
            id: scroller
            readonly property real natural: Math.min(column.implicitHeight, Math.max(120, card.maxHeight - 30))
            width: body.width
            height: natural
            visible: !card.empty
            contentHeight: column.implicitHeight
            // Only clipped when it scrolls, so focus rings drawn just outside the
            // cards are not cut off.
            clip: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            T.ScrollBar.vertical: UI.ScrollBar {}

            Column {
                id: column
                width: scroller.width
                spacing: 14

                Repeater {
                    id: groups
                    model: card.apps

                    Column {
                        id: group

                        required property string modelData
                        property alias items: items

                        width: column.width
                        spacing: 10

                        KItemModels.KSortFilterProxyModel {
                            id: ofApp
                            sourceModel: newestFirst
                            filterRowCallback: (row, parent) => card.appAt(newestFirst.index(row, 0, parent)) === group.modelData
                        }

                        Row {
                            x: 4
                            height: 14
                            spacing: 8
                            visible: group.modelData.length > 0 && items.count > 0
                            opacity: card.clearing ? 0 : 1
                            Behavior on opacity { NumberAnimation { duration: UI.Style.motionNormal; easing.type: UI.Style.easeExit } }

                            Kirigami.Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                height: 16
                                visible: source !== ""
                                source: items.count > 0 && items.itemAt(0) ? String(items.itemAt(0).n?.applicationIconName || "") : ""
                                roundToIconSize: false
                            }

                            UI.Label {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, group.width - 40)
                                text: group.modelData
                                size: 12
                                font.weight: UI.Style.weightSemiBold
                                color: UI.Style.inkMuted
                                Accessible.role: Accessible.Heading
                            }
                        }

                        Repeater {
                            id: items
                            model: ofApp

                            NotificationItem {
                                id: entry

                                required property var model
                                required property int index

                                width: group.width
                                notification: model
                                now: card.now
                                function sourceIndex(): var {
                                    return newestFirst.mapToSource(ofApp.mapToSource(ofApp.index(index, 0)));
                                }

                                onDefaultActionInvoked: card.clock.invokeDefault(card.history, sourceIndex(), !!model.resident)
                                onActionInvoked: name => card.clock.invokeAction(card.history, sourceIndex(), name, !!model.resident)
                                // The last one does not close up first: the card eases
                                // straight from it to the empty state.
                                onCloseRequested: leave(0, card.history.count > 1, () => card.clock.closeNotification(card.history, entry.sourceIndex()))

                                // Leaving, as on Windows: it slides off to the
                                // right as it fades, then the gap closes up.
                                // Removed from the model only once it is gone,
                                // and kept hidden until the model lets it go, so
                                // it never flashes back in between.
                                property real collapse: 1
                                property bool leaving: false
                                height: implicitHeight * collapse
                                clip: leaving || enterAnim.running
                                transform: Translate { id: slide }

                                // Arriving while the card is open, it opens up
                                // its place, slides in from the right and fades
                                // in, and the card grows with it. The first one
                                // into an empty card comes with the card's own
                                // change of size instead.
                                Component.onCompleted: {
                                    if (card.arrived(Number(model.notificationId)) && card.clock.expanded && !swap.running) {
                                        enterAnim.start();
                                    }
                                }

                                ParallelAnimation {
                                    id: enterAnim
                                    NumberAnimation { target: entry; property: "collapse"; from: 0; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
                                    NumberAnimation { target: entry; property: "opacity"; from: 0; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
                                    NumberAnimation { target: slide; property: "x"; from: UI.Style.reducedMotion ? 0 : entry.width * 0.25; to: 0; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
                                }

                                function leave(delay: int, closeUp: bool, done: var): void {
                                    if (leaving) {
                                        return;
                                    }
                                    leaving = true;
                                    enterAnim.stop();
                                    leaveAnim.delay = delay;
                                    leaveAnim.closeUp = closeUp;
                                    leaveAnim.done = done;
                                    leaveAnim.start();
                                }

                                // A notification that stays (a running job, or one
                                // the app keeps) comes back into place.
                                function settle(): void {
                                    leaveAnim.stop();
                                    enterAnim.stop();
                                    stayed.stop();
                                    leaving = false;
                                    slide.x = 0;
                                    opacity = 1;
                                    collapse = 1;
                                }

                                SequentialAnimation {
                                    id: leaveAnim
                                    property int delay: 0
                                    property var done: null
                                    property bool closeUp: true
                                    PauseAnimation { duration: leaveAnim.delay }
                                    ParallelAnimation {
                                        NumberAnimation { target: slide; property: "x"; to: entry.width * 0.5; duration: UI.Style.motionNormal; easing.type: UI.Style.easeExit }
                                        NumberAnimation { target: entry; property: "opacity"; to: 0; duration: UI.Style.motionNormal; easing.type: UI.Style.easeExit }
                                    }
                                    NumberAnimation { target: entry; property: "collapse"; to: leaveAnim.closeUp ? 0 : 1; duration: leaveAnim.closeUp ? UI.Style.motionFast : 0; easing: UI.Style.easeOut }
                                    ScriptAction {
                                        script: {
                                            const done = leaveAnim.done;
                                            leaveAnim.done = null;
                                            if (done) {
                                                done();
                                            }
                                            stayed.restart();
                                        }
                                    }
                                }

                                // Still here well after it was closed: the app
                                // keeps it (a running job, a resident one), so it
                                // comes back.
                                Timer {
                                    id: stayed
                                    interval: 1500
                                    onTriggered: if (entry.leaving) entry.settle()
                                }
                                onKillJobRequested: card.history.killJob(sourceIndex())
                                onLinkActivated: link => {
                                    Qt.openUrlExternally(link);
                                    card.clock.expanded = false;
                                }
                                onMenuRequested: (x, y) => card.showMenu(entry, x, y)
                            }
                        }
                    }
                }
            }
        }

        // EmptyStates.dc: a calm answer instead of a blank card, and where to
        // change what may notify.
        ColumnLayout {
            id: emptyState
            visible: card.empty
            // It fades in with a small rise as the card eases down to it.
            y: 14
            width: body.width
            opacity: 0
            transform: Translate { id: emptyRise }
            onVisibleChanged: {
                emptyIn.stop();
                opacity = 0;
                if (visible) {
                    emptyIn.start();
                }
            }

            ParallelAnimation {
                id: emptyIn
                NumberAnimation { target: emptyState; property: "opacity"; from: 0; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
                NumberAnimation { target: emptyRise; property: "y"; from: UI.Style.reducedMotion ? 0 : 8; to: 0; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
            }
            Component.onCompleted: if (visible) opacity = 1
            spacing: 12

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                radius: 32
                color: UI.Style.accentSoft

                UI.Glyph {
                    anchors.centerIn: parent
                    width: 30
                    height: 30
                    path: "M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15zM10 20a2 2 0 0 0 4 0"
                    strokeWidth: 1.9
                    color: UI.Style.accentText
                }
            }

            UI.Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("You're all caught up")
                size: 15
                font.weight: UI.Style.weightSemiBold
            }

            UI.Label {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.min(280, card.width)
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("New notifications from your apps will appear here.")
                color: UI.Style.inkMuted
                lineHeight: 1.5
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }

            CardButton {
                id: settingsLink
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 4
                Layout.preferredWidth: settingsLabel.implicitWidth + 12
                Layout.preferredHeight: 24
                radius: 6
                hoverColor: "transparent"
                accessibleName: qsTr("Notification settings")
                Accessible.role: Accessible.Link
                onClicked: card.clock.openSettings("notifications")

                UI.Label {
                    id: settingsLabel
                    anchors.centerIn: parent
                    text: qsTr("Notification settings")
                    color: UI.Style.accentText
                    font.underline: settingsLink.hovered
                }
            }
        }
    }
}
