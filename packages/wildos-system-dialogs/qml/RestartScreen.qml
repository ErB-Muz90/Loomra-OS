import QtQuick
import QtQuick.Window
import WildOS.UI as UI
import WildOS.SystemDialogs
import WildOS.SystemDialogs.Backend

// The countdown before a restart nobody clicked (#232): every screen dims
// and blurs under a layer surface above every window, full screen apps and
// games included, which holds the keyboard so typing cannot carry on
// unseen. The card is the restart prompt's, with Restart now and Snooze.
Window {
    id: window

    readonly property bool open: Prompts.showing === "restartcountdown"

    visible: false
    color: "transparent"
    title: card.title

    Surface {
        id: surface
        window: window
        role: "overlay"
        scope: "wildos-restart"
    }

    Rectangle {
        id: dim
        anchors.fill: parent
        color: Qt.rgba(UI.Style.scrim.r, UI.Style.scrim.g, UI.Style.scrim.b, surface.blurAvailable ? 0.55 : 0.8)
    }

    // Clicks on the dim do nothing.
    MouseArea {
        anchors.fill: parent
    }

    RestartCard {
        id: card
        x: Math.round((window.width - width) / 2)
        y: Math.max(24, Math.min(Math.round(window.height * 0.21), window.height - height - 24))
        height: implicitHeight
        security: Prompts.info.security === true
        summary: Prompts.info.summary || ""
        countdown: true
        automatic: Prompts.info.automatic === true
        seconds: Prompts.countdown
        onRestartNow: Prompts.restartNow()
        onSnoozed: minutes => Prompts.snooze(minutes)
        onNotNow: Prompts.snooze(60)
    }

    ParallelAnimation {
        id: arrive
        NumberAnimation { target: dim; property: "opacity"; from: 0; to: 1; duration: UI.Style.motionFast; easing: UI.Style.easeOut }
        NumberAnimation { target: card; property: "opacity"; from: 0; to: 1; duration: UI.Style.motionFast; easing: UI.Style.easeOut }
        NumberAnimation { target: card; property: "scale"; from: UI.Style.scaleEnter; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
    }

    Instantiator {
        model: Qt.application.screens
        delegate: Backdrop {
            required property var modelData
            required property int index
            targetScreen: Qt.application.screens[index]
            open: surface.host.length > 0 && modelData.name !== surface.host
        }
    }

    function apply() {
        if (open) {
            surface.show();
            card.takeFocus();
            arrive.restart();
        } else {
            surface.hide();
        }
    }

    onOpenChanged: apply()
    Component.onCompleted: {
        if (open) {
            apply();
        }
    }
}
