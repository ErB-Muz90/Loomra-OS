import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// "Ready to play on Steam?", when a game launcher (Steam, Heroic, Lutris)
// has just been installed (wildos-game-launchers in wildos-helpers asks
// for it, once per launcher). Offers the two things games need that Wild
// OS keeps off: Steam and 32-bit apps (Settings > Privacy and security >
// Compatibility) and anti-cheat support (what Settings > Gaming >
// Anti-cheat can turn on without the firmware). Both count from the next
// start-up, so the card says so before anything is done and asks again
// before restarting.
//
// compat: off, locked (Strict and Maximum keep 32-bit apps off), pending
// (on after a restart) or on. antiCheat: off or on. stage: ask, working
// or done.
PromptCard {
    id: card

    property string launcherName
    property string iconName
    property string compat: "off"
    property string antiCheat: "off"
    // Whether turning anti-cheat support on takes a restart, which it does
    // until programs are allowed to watch the ones they start.
    property bool antiCheatRestart: true
    property string stage: "ask"
    property string step
    property string error
    // After the work: what was turned on, and whether a restart is due.
    property bool turnedOn32bit: false
    property bool turnedOnAntiCheat: false
    property bool restartDue: false

    readonly property bool canCompat: compat === "off"
    readonly property bool canAntiCheat: antiCheat === "off"
    readonly property bool wantCompat: canCompat && compatChoice.tick.checked
    readonly property bool wantAntiCheat: canAntiCheat && antiCheatChoice.tick.checked
    readonly property bool working: stage === "working"
    // Strict protection with anti-cheat already on leaves nothing to turn
    // on here; the main button goes to Settings instead.
    readonly property bool nothingToDo: !canCompat && !canAntiCheat

    signal accepted(bool with32bit, bool withAntiCheat)
    signal cancelled()
    signal restartChosen()
    signal settingsChosen(string page)

    width: 460
    title: {
        if (stage === "done") {
            return restartDue ? qsTr("Restart to finish") : qsTr("Ready to play");
        }
        return launcherName.length > 0 ? qsTr("Ready to play on %1?").arg(launcherName) : qsTr("Ready to play?");
    }
    text: {
        let line;
        if (stage === "done") {
            if (turnedOn32bit && turnedOnAntiCheat) {
                line = qsTr("Steam and 32-bit games and anti-cheat support are on.");
            } else if (turnedOn32bit) {
                line = qsTr("Steam and 32-bit games are on.");
            } else if (turnedOnAntiCheat) {
                line = qsTr("Anti-cheat support is on.");
            } else {
                line = "";
            }
            if (restartDue) {
                const restartLine = turnedOnAntiCheat && !turnedOn32bit
                    ? qsTr("It starts working after a restart. Open apps are asked to save first.")
                    : qsTr("They start working after a restart. Open apps are asked to save first.");
                line += (line.length > 0 ? " " : "") + restartLine;
            }
        } else {
            line = launcherName.length > 0
                ? qsTr("We noticed you installed %1. Many games need the two things below, which Loomra OS keeps off for security. Turning them on lowers your protection a little.").arg(launcherName)
                : qsTr("Many games need the two things below, which Loomra OS keeps off for security. Turning them on lowers your protection a little.");
        }
        return card.error.length > 0 ? card.error + (line.length > 0 ? " " + line : "") : line;
    }

    picture: AppPicture {
        iconName: card.iconName.length > 0 ? card.iconName : "applications-games"
    }

    component Choice: RowLayout {
        id: choice

        property alias tick: box
        property string heading
        property string line
        // A choice Strict protection keeps off stays readable, as it says
        // why.
        property bool dimmed: !box.enabled

        Layout.fillWidth: true
        spacing: 10

        UI.CheckBox {
            id: box
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: -4
            Accessible.name: choice.heading
            Accessible.description: choice.line
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            opacity: choice.dimmed ? UI.Style.disabledOpacity : 1

            UI.Label {
                Layout.fillWidth: true
                text: choice.heading
                size: 13
                font.weight: UI.Style.weightSemiBold
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            UI.Label {
                Layout.fillWidth: true
                text: choice.line
                size: 12
                color: UI.Style.inkStatus
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            TapHandler {
                enabled: box.enabled
                onTapped: box.toggle()
            }
        }
    }

    extra: [
        ColumnLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 12
            visible: card.stage !== "done"

            Choice {
                id: compatChoice
                tick.checked: card.compat !== "locked"
                tick.enabled: card.canCompat && !card.working
                dimmed: card.compat !== "locked" && !tick.enabled
                heading: qsTr("Steam and 32-bit games")
                line: card.compat === "locked"
                    ? qsTr("Strict and Maximum protection keep this off. To use it, choose Standard protection in Settings > Privacy and security.")
                    : card.compat === "pending" ? qsTr("Already on. It starts working after your next restart.")
                    : card.compat === "on" ? qsTr("Already on.")
                    : qsTr("Lets Steam and older games run, and turns on game controller support.")
            }

            Choice {
                id: antiCheatChoice
                tick.checked: true
                tick.enabled: card.canAntiCheat && !card.working
                heading: qsTr("Anti-cheat support")
                line: card.antiCheat === "on"
                    ? qsTr("Already on.")
                    : qsTr("Lets online games that use Easy Anti-Cheat start. Some also need steps in your PC's firmware, which Settings shows you.")
            }

            UI.Label {
                Layout.fillWidth: true
                visible: (card.wantCompat || (card.wantAntiCheat && card.antiCheatRestart)) && !card.working
                text: card.wantCompat && card.wantAntiCheat
                    ? qsTr("Turning these on takes a restart. Loomra OS asks before it restarts, so you can finish what you are doing first.")
                    : qsTr("Turning this on takes a restart. Loomra OS asks before it restarts, so you can finish what you are doing first.")
                size: 12
                font.weight: UI.Style.weightSemiBold
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            RowLayout {
                Layout.fillWidth: true
                visible: card.working
                spacing: 10

                UI.Spinner {
                    Layout.alignment: Qt.AlignTop
                    size: 16
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: card.step.length > 0 ? card.step : qsTr("Waiting for your password")
                    size: 12
                    color: UI.Style.inkStatus
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }
            }
        },
        UI.Label {
            Layout.fillWidth: true
            visible: card.stage === "done" && card.turnedOnAntiCheat
            text: qsTr("Some games also need Secure Boot and other firmware settings. Anti-cheat in Settings shows what is left.")
            size: 13
            color: UI.Style.inkStatus
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    ]

    footerStart: [
        FooterLink {
            id: settingsLink
            visible: !card.nothingToDo || card.stage === "done"
            enabled: !card.working
            text: card.stage === "done" && card.turnedOnAntiCheat ? qsTr("Anti-cheat settings") : qsTr("More in Settings")
            onClicked: card.settingsChosen(card.stage === "done" && card.turnedOnAntiCheat ? "anticheat"
                                           : card.compat === "locked" && !card.canAntiCheat ? "privacy" : "gaming")
        }
    ]

    buttons: [
        UI.Button {
            id: mainButton
            kind: "primary"
            busy: card.working
            enabled: card.stage === "done" || card.nothingToDo || (!card.working && (card.wantCompat || card.wantAntiCheat))
            text: card.stage === "done" ? (card.restartDue ? qsTr("Restart now") : qsTr("Done"))
                : card.nothingToDo ? qsTr("Open Settings") : qsTr("Turn on")
            onClicked: {
                if (card.nothingToDo && card.stage !== "done") {
                    card.settingsChosen("privacy");
                } else if (card.stage === "done") {
                    if (card.restartDue) {
                        card.restartChosen();
                    } else {
                        card.cancelled();
                    }
                } else {
                    card.accepted(card.wantCompat, card.wantAntiCheat);
                }
            }
        },
        UI.Button {
            id: laterButton
            visible: card.stage !== "done" || card.restartDue
            enabled: !card.working
            text: card.stage === "done" ? qsTr("Later") : qsTr("Not now")
            onClicked: card.cancelled()
        }
    ]

    Keys.onEscapePressed: {
        if (!card.working) {
            card.cancelled();
        }
    }
    // Enter keeps things as they are: both lower protection, so turning
    // them on takes a deliberate click (and the password), as on the
    // 32-bit card. Once done, Enter takes the restart's safe choice too.
    function takeFocus() {
        (laterButton.visible ? laterButton : mainButton).forceActiveFocus();
    }
}
