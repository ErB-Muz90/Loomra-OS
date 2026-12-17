import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import WildOS.Settings
import WildOS.UI as UI

// Gamescope's card on the Steam and games page: the switch that installs it
// for whichever Steam is on this PC (settings-gamescope), then the launch
// option that starts a game inside it at this screen's size, ready to copy.
// Steam has no setting for every game, so it goes in one game at a time.
ColumnLayout {
    id: section

    readonly property bool usable: Compat32.enabled && !Compat32.locked
    readonly property bool hasSteam: Compat32.steamDeb || Compat32.steamInstalled
    readonly property string command: "gamescope -f -W %1 -H %2 -- %command%"
        .arg(Math.round(Screen.width * Screen.devicePixelRatio))
        .arg(Math.round(Screen.height * Screen.devicePixelRatio))

    Layout.fillWidth: true
    spacing: 10
    visible: Compat32.available && usable

    SectionTitle {
        text: qsTr("Gamescope")
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "games"
                minHeight: 64
                title: qsTr("Gamescope for games")
                description: Compat32.gamescopeBusy
                    ? (Compat32.gamescope ? qsTr("Removing gamescope…") : qsTr("Downloading gamescope…"))
                    : !section.hasSteam && !Compat32.gamescope
                    ? qsTr("Runs a game in a window of its own size: upscale an older game to your screen, or give it a resolution or frame rate cap of its own. Install Steam first: find it in the Store, which takes you to Valve's download. This switch works as soon as Steam is installed.")
                    : qsTr("Runs a game in a window of its own size: upscale an older game to your screen, or give it a resolution or frame rate cap of its own.")
                status: gamescopeToggle.checked ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    id: gamescopeToggle
                    anchors.verticalCenter: parent.verticalCenter
                    checked: Compat32.gamescope
                    enabled: !Compat32.gamescopeBusy && (section.hasSteam || Compat32.gamescope)
                    Accessible.name: qsTr("Gamescope for games")
                    onToggled: {
                        gamescopeError.text = "";
                        Compat32.setGamescope(checked);
                    }
                }
            }

            UI.SettingRow {
                visible: Compat32.gamescope && !Compat32.gamescopeBusy
                title: section.command
                description: qsTr("In Steam, right-click a game, choose Properties and paste this into its launch options. Add -F fsr before the -- to upscale with FSR. If a game stutters or shows a black screen, take it out again.")
                leading: Item { width: 20; height: 1 }

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: copied.running ? qsTr("Copied") : qsTr("Copy")
                    onClicked: {
                        clipboard.text = section.command;
                        clipboard.selectAll();
                        clipboard.copy();
                        copied.restart();
                    }
                }
            }
        }

        Connections {
            target: Compat32
            // Stays where it was flipped while it downloads.
            function onChanged() {
                if (!Compat32.gamescopeBusy) {
                    gamescopeToggle.checked = Compat32.gamescope;
                }
            }
            function onGamescopeFailed(message) { gamescopeError.text = message }
        }
    }

    Timer {
        id: copied
        interval: 2000
    }

    TextEdit {
        id: clipboard
        visible: false
    }

    UI.Label {
        id: gamescopeError
        visible: text.length > 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        size: 13
        color: UI.Style.warning
    }
}
