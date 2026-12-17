import QtQuick
import WildOS.Files
import WildOS.UI as UI

// Files On-Demand's mark on a file in a cloud drive, where File Explorer
// puts it: a cloud while it is online only, a green tick once it is on this
// PC, a solid green tick when it is always kept here, and arrows while it
// is going up or coming down.
Item {
    id: badge

    property url url
    property real size: 12
    // CloudDrives.revision is part of the test so the badge is read again
    // when a file changes state; compiled ahead of time, the comma form
    // `(CloudDrives.revision, ...)` dropped it.
    readonly property string status: CloudDrives.any && CloudDrives.revision >= 0 ? CloudDrives.status(badge.url) : ""
    readonly property bool ticked: status === "local" || status === "pinned"

    width: size
    height: size
    visible: status.length > 0

    Accessible.role: Accessible.Indicator
    Accessible.name: status === "online" ? qsTr("Available when online")
                   : status === "local" ? qsTr("Available on this device")
                   : status === "pinned" ? qsTr("Always available on this device")
                   : status === "syncing" ? qsTr("Sync pending")
                   : ""

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: badge.status === "pinned" ? UI.Style.success : UI.Style.windowOpaque
        border.width: badge.status === "local" ? Math.max(1, badge.size / 10) : 0
        border.color: UI.Style.success
    }

    UI.Icon {
        anchors.centerIn: parent
        size: badge.ticked ? badge.size * 0.62 : badge.size * 0.78
        strokeWidth: badge.size <= 12 ? 2.6 : 2.2
        name: badge.status === "online" ? "cloud" : badge.status === "syncing" ? "refresh" : "check"
        color: badge.status === "pinned" ? UI.Style.windowOpaque
             : badge.ticked ? UI.Style.success
             : UI.Style.accent
    }
}
