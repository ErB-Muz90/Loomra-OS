import QtQuick
import WildOS.UI as UI

// The ribbon's Sync in Calendar, People and Tasks: the same labelled button
// as Mail's. With no account behind the page (only what is kept on this PC)
// there is nothing to check, so it is greyed out, as Outlook greys out
// Send/Receive with no account, and says why on hover. A disabled button
// takes no hover, so the hover is watched from beside it.
Item {
    id: sync

    property bool canSync: true
    property bool syncing: false
    property string tip: qsTr("Check for changes")
    property alias iconOnly: button.iconOnly
    signal clicked

    implicitWidth: button.implicitWidth
    implicitHeight: button.implicitHeight

    CommandButton {
        id: button
        anchors.fill: parent
        text: qsTr("Sync")
        iconName: "refresh"
        tip: sync.tip
        enabled: sync.canSync
        spinning: sync.syncing && sync.canSync
        onClicked: sync.clicked()
    }

    HoverHandler {
        id: idleHover
        enabled: !sync.canSync
    }

    UI.Tooltip {
        visible: idleHover.hovered
        text: qsTr("No account to sync")
    }
}
