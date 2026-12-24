import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// What's new (Updates > What's new): what the builds this computer has had
// changed, newest first, from the same notes as the Updates page. A line
// about a new setting links to it. Builds that came since the page was last
// opened are marked New; opening it clears the dot on Updates in the
// sidebar and the line on Home.
PageScroll {
    id: page

    // Taken as the page opens, so the builds marked New stay marked while
    // it is being read. 0 the first time: then only the newest is New.
    property int seenBefore: 0
    property int newestBefore: 0

    Component.onCompleted: {
        seenBefore = WhatsNew.seen;
        newestBefore = WhatsNew.latest;
        WhatsNew.markSeen();
    }

    // Notes that arrive while the page is open (the first fetch on a new
    // install) count as seen too.
    Connections {
        target: WhatsNew
        function onLatestChanged() {
            WhatsNew.markSeen();
        }
    }

    UI.Label {
        Layout.fillWidth: true
        visible: Updates.installedBuild > 0
        text: qsTr("You have Loomra OS build %1. Here is what the latest updates changed, newest first. Where an update added a setting, its link takes you to it.").arg(Updates.installedBuild)
        color: UI.Style.inkMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    UI.Card {
        Layout.fillWidth: true
        visible: WhatsNew.builds.length === 0

        UI.SettingRow {
            width: parent.width
            iconName: "info"
            title: qsTr("Nothing to show yet")
            description: qsTr("The notes come from the Loomra OS update site, and appear once Settings has reached it.")
        }
    }

    Repeater {
        model: WhatsNew.builds

        ColumnLayout {
            id: build
            required property var modelData
            required property int index
            readonly property bool fresh: modelData.items.length > 0
                && (page.seenBefore > 0 ? modelData.build > page.seenBefore : modelData.build === page.newestBefore)

            Layout.fillWidth: true
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                SectionTitle {
                    text: Format.isValid(build.modelData.date)
                        ? qsTr("Build %1, %2").arg(build.modelData.build).arg(Format.dayText(build.modelData.date))
                        : qsTr("Build %1").arg(build.modelData.build)
                }

                UI.Chip {
                    visible: build.fresh
                    text: qsTr("New")
                }

                Item {
                    Layout.fillWidth: true
                }
            }

            UI.Card {
                Layout.fillWidth: true
                padding: 18

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    BuildNotes {
                        Layout.fillWidth: true
                        visible: build.modelData.items.length > 0
                        builds: [build.modelData]
                        // The newest build is the one most people came for.
                        limit: build.index === 0 ? 12 : 4
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        visible: build.modelData.items.length === 0
                        text: qsTr("Small changes under the surface.")
                        size: 13
                        color: UI.Style.inkStatus
                    }
                }
            }
        }
    }
}
