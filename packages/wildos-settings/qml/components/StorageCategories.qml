import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// What is using a drive, largest first, as Windows 11's Storage lists it:
// the biggest few, then Show more categories for the rest. While the
// drive is being measured, a spinner and how far it has got.
ColumnLayout {
    id: list

    // StorageUsage's breakdown of the drive, or null while measuring.
    property var result: null
    // Title and icon for each category key (StoragePage.words).
    property var words: ({})
    property bool expanded: false
    readonly property int shortList: 5

    signal opened(string key)

    // Empty categories are left out, except one that could not be counted:
    // saying so is the honest answer.
    readonly property var shown: result ? result.categories.filter(c => c.bytes > 0 || !c.known) : []

    spacing: 10

    UI.Card {
        Layout.fillWidth: true
        visible: list.result === null
        implicitHeight: measuring.implicitHeight + 36

        ColumnLayout {
            id: measuring
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                UI.Spinner {
                    running: list.result === null && list.visible
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: qsTr("Looking at what is using space")
                    wrapMode: Text.Wrap
                }
            }

            UI.ProgressBar {
                Layout.fillWidth: true
                barHeight: 4
                value: StorageUsage.progress
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: list.result !== null

        Column {
            width: parent.width

            Repeater {
                model: list.expanded ? list.shown : list.shown.slice(0, list.shortList)

                StorageBarRow {
                    required property var modelData
                    readonly property var word: list.words[modelData.key] || ({})
                    width: parent.width
                    iconName: word.icon || "folder"
                    title: word.title || modelData.key
                    bytes: modelData.bytes
                    sizeText: !modelData.known && modelData.bytes === 0 ? qsTr("Not counted") : ""
                    share: list.result.used > 0 ? modelData.bytes / list.result.used : 0
                    chevron: true
                    onClicked: list.opened(modelData.key)
                }
            }

            UI.SettingRow {
                width: parent.width
                visible: list.shown.length > list.shortList
                title: list.expanded ? qsTr("Show fewer categories") : qsTr("Show more categories")
                iconName: list.expanded ? "chevron-up" : "chevron-down"
                interactive: true
                onClicked: list.expanded = !list.expanded
            }
        }
    }
}
