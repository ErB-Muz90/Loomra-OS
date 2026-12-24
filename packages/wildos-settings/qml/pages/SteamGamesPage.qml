import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Steam and games: the 32-bit switch (the same section as in Privacy and
// security), the performance overlay's own card, gamescope's, and GameMode, which comes
// with it, can be switched off on its own, and needs one launch option per
// game in Steam.
// Then Windows games: Loomra OS Proton and the Windows drives games are
// played from.
PageScroll {
    id: page

    // Steam may have been installed since Settings last looked.
    Component.onCompleted: Compat32.refresh()

    SteamGamingSection {
        title: qsTr("Steam and 32-bit games")
    }

    GameOverlaySection {}

    GamescopeSection {}

    WindowsGamesSection {}

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10
        visible: Compat32.available

        SectionTitle {
            text: qsTr("GameMode")
        }

        UI.Card {
            Layout.fillWidth: true

            UI.SettingRow {
                id: gameModeRow
                readonly property bool usable: Compat32.enabled && !Compat32.locked && Compat32.gameModeInstalled

                width: parent.width
                iconName: "games"
                minHeight: 64
                title: qsTr("Full processor speed while a game runs")
                description: !(Compat32.enabled && !Compat32.locked)
                    ? qsTr("Comes with Steam and 32-bit apps. Turn that on above to use it.")
                    : Compat32.gameMode
                    ? qsTr("On. In Steam, right-click a game, choose Properties and add gamemoderun %command% to its launch options. A few games turn it on by themselves.")
                    : qsTr("Off. Games run at the processor's usual speed.")
                status: usable && Compat32.gameMode ? qsTr("On") : qsTr("Off")

                Connections {
                    target: Compat32
                    // Back to what is set if the change did not take.
                    function onChanged() {
                        gameModeToggle.checked = gameModeRow.usable && Compat32.gameMode;
                    }
                }

                UI.Toggle {
                    id: gameModeToggle
                    anchors.verticalCenter: parent.verticalCenter
                    checked: gameModeRow.usable && Compat32.gameMode
                    enabled: gameModeRow.usable
                    Accessible.name: qsTr("GameMode")
                    onToggled: Compat32.setGameMode(checked)
                }
            }
        }
    }
}
