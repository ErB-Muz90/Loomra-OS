pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.workspace.dbus as DBus
import WildOS.UI as UI
import org.wildos.shell as WildOS

// Left of the shield while an install's card is hidden: a ring that fills
// as the install goes, sand while it waits for you. Pointing at it says
// what is installing; a click brings the card back. The install card
// (wildos-dialogs) holds org.wildos.InstallsTray on the session bus only
// while there is something to show here, so nothing is asked the rest of
// the time and the icon takes no room.
PlasmoidItem {
    id: installs

    readonly property string service: "org.wildos.InstallsTray"
    readonly property string path: "/org/wildos/InstallsTray"

    // {shown, app, state, progress, right, count}
    property var info: ({})
    readonly property bool shown: watcher.registered && info.shown === true
    readonly property bool waiting: info.state === "waiting-input" || info.state === "waiting-password"
    readonly property string app: info.app || ""

    readonly property string title: {
        switch (info.state) {
        case "downloading": return qsTr("Downloading %1").arg(app);
        case "setup": return qsTr("Setting up %1").arg(app);
        case "waiting-input": return qsTr("%1's installer is asking something").arg(app);
        case "waiting-password": return qsTr("%1 needs your password to carry on").arg(app);
        default: return qsTr("Installing %1").arg(app);
        }
    }
    readonly property string hint: waiting ? qsTr("Waiting for you. Click to show.")
        : (info.right || "").length > 0 ? qsTr("%1. Click to show.").arg(info.right)
        : qsTr("Click to show.")

    DBus.DBusServiceWatcher {
        id: watcher
        busType: DBus.BusType.Session
        watchedService: installs.service
        onRegisteredChanged: {
            if (registered) {
                installs.refresh();
            } else {
                installs.info = {};
            }
        }
    }

    property bool asking: false

    function refresh(): void {
        if (asking) {
            return;
        }
        asking = true;
        const reply = DBus.SessionBus.asyncCall({
            service: installs.service,
            path: installs.path,
            iface: installs.service,
            member: "State"
        });
        reply.finished.connect(() => {
            asking = false;
            if (reply.isError) {
                return;
            }
            try {
                installs.info = JSON.parse(String(reply.value));
            } catch (e) {
                installs.info = {};
            }
        });
    }

    // Only while the card is hidden: often enough for the ring to move
    // smoothly, and nothing at all the rest of the time.
    Timer {
        running: watcher.registered
        repeat: true
        interval: 400
        onTriggered: installs.refresh()
    }

    function showCard(): void {
        DBus.SessionBus.asyncCall({
            service: installs.service,
            path: installs.path,
            iface: installs.service,
            member: "Show"
        });
    }

    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    Plasmoid.icon: "download"
    Plasmoid.title: qsTr("Installs")
    Plasmoid.status: shown ? PlasmaCore.Types.ActiveStatus : PlasmaCore.Types.HiddenStatus
    toolTipMainText: shown ? title : ""
    toolTipSubText: shown ? hint : ""

    preferredRepresentation: compactRepresentation
    compactRepresentation: MouseArea {
        id: button

        // The size of the Updates icon's button beside it: 4 px less than
        // the tray's 32 px cell along the bar keeps the icons 32 px apart
        // across the panel's 4 px spacing, and the 30 px hover keeps a gap
        // to the shield's.
        readonly property real s: WildOS.TaskbarStyle.scale
        readonly property bool vertical: WildOS.TaskbarStyle.vertical
        readonly property int along: Math.round(32 * s) - 4
        readonly property int hover: Math.round(30 * s)
        readonly property int across: Math.round(44 * s)

        Layout.minimumWidth: vertical ? across : along
        Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
        Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
        Layout.minimumHeight: vertical ? along : across
        Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
        Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY

        hoverEnabled: true
        Accessible.role: Accessible.Button
        Accessible.name: installs.title
        Accessible.description: installs.hint
        onClicked: installs.showCard()

        Rectangle {
            anchors.centerIn: parent
            width: button.vertical ? Math.round(40 * button.s) : button.hover
            height: button.vertical ? button.hover : Math.round(40 * button.s)
            radius: 8 * button.s
            Behavior on color {
                enabled: button.containsMouse
                ColorAnimation { duration: UI.Style.hoverDuration }
            }
            color: button.pressed ? UI.Style.surfacePressed : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
        }

        InstallRing {
            anchors.centerIn: parent
            width: Math.round(20 * button.s)
            height: Math.round(20 * button.s)
            progress: installs.info.progress === undefined ? -1 : installs.info.progress
            waiting: installs.waiting
        }
    }
}
