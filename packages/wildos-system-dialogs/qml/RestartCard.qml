import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// "Restart to finish updating" (SystemPrompts.dc, top right): the person
// restarts now, or picks a time from the list and confirms it with
// Schedule, or says not now and is asked again later. As the countdown
// (RestartScreen), before a restart at a time they picked or one made while
// nobody is using the PC: Restart now, or Snooze for a while. Snooze has
// the focus there, so Enter or Space typed into it never restarts.
PromptCard {
    id: card

    property bool security: false
    // "3 fixes and 2 improvements", when Settings knows what the update brings.
    property string summary
    property bool countdown: false
    // A restart nobody picked a time for, as no one is using the PC.
    property bool automatic: false
    property int seconds: 0
    property string scheduled
    property var times: []
    property bool picked: false

    signal restartNow()
    signal scheduleAt(string when)
    signal notNow()
    signal snoozed(int minutes)

    width: 400
    title: countdown ? qsTr("Restarting to finish updating") : qsTr("Restart to finish updating")
    text: countdown && automatic
        ? (seconds === 1 ? qsTr("Loomra OS will restart in 1 second, as no one is using the PC. Apps with unsaved work will ask to save it first.")
                         : qsTr("Loomra OS will restart in %1 seconds, as no one is using the PC. Apps with unsaved work will ask to save it first.").arg(seconds))
        : countdown
        ? (seconds === 1 ? qsTr("Loomra OS will restart in 1 second, at the time you chose. Your apps and windows will reopen where you left them.")
                         : qsTr("Loomra OS will restart in %1 seconds, at the time you chose. Your apps and windows will reopen where you left them.").arg(seconds))
        : (security ? (summary.length > 0 ? qsTr("A security update is ready, with %1.").arg(summary) : qsTr("A security update is ready."))
                    : (summary.length > 0 ? qsTr("An update is ready, with %1.").arg(summary) : qsTr("An update is ready.")))
            + " " + qsTr("Your apps and windows will reopen where you left them.")

    picture: Rectangle {
        width: 40
        height: 40
        radius: 20
        color: UI.Style.accentAlpha(0.16, 0.12)

        UI.Icon {
            anchors.centerIn: parent
            name: "restart"
            size: 20
            color: UI.Style.accentText
        }
    }

    extra: [
        UI.Label {
            Layout.fillWidth: true
            visible: !card.countdown
            text: card.scheduled.length > 0 && !card.picked
                ? qsTr("Restarting %1. Or pick another time:").arg(card.scheduled.charAt(0).toLowerCase() + card.scheduled.slice(1))
                : qsTr("Or restart automatically:")
            size: 12
            color: UI.Style.inkStatus
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        },
        UI.ComboBox {
            id: when
            Layout.fillWidth: true
            implicitHeight: 32
            visible: !card.countdown && card.times.length > 0
            model: card.times
            Accessible.name: qsTr("Restart automatically")
            onActivated: card.picked = true
        },
        UI.Label {
            Layout.fillWidth: true
            visible: card.countdown
            text: qsTr("Snooze for:")
            size: 12
            color: UI.Style.inkStatus
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        },
        UI.ComboBox {
            id: snoozeFor
            Layout.fillWidth: true
            implicitHeight: 32
            visible: card.countdown
            model: [
                { value: 5, text: qsTr("5 minutes") },
                { value: 60, text: qsTr("1 hour") },
                { value: 240, text: qsTr("4 hours") }
            ]
            currentIndex: 1
            Accessible.name: qsTr("Snooze for")
        }
    ]

    buttons: [
        UI.Button {
            id: nowButton
            kind: "primary"
            text: qsTr("Restart now")
            onClicked: card.restartNow()
        },
        UI.Button {
            id: laterButton
            text: card.countdown ? qsTr("Snooze") : card.picked ? qsTr("Schedule") : qsTr("Not now")
            onClicked: card.countdown ? card.snoozed(snoozeFor.currentValue) : card.picked ? card.scheduleAt(when.currentValue) : card.notNow()
        }
    ]

    onTimesChanged: picked = false
    Keys.onEscapePressed: card.countdown ? card.snoozed(snoozeFor.currentValue) : card.notNow()
    function takeFocus() {
        if (countdown) {
            laterButton.forceActiveFocus();
        } else {
            nowButton.forceActiveFocus();
        }
    }
}
