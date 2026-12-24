import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Typing methods: the languages typed through a method on the English keys
// (Chinese, Japanese, Korean, Vietnamese, Bangla, Hindi and others), kept
// apart from the keyboard layouts so neither list grows into the other. An
// added method sits in the keyboard list (Windows key + Space reaches it, as
// Windows' input method keyboards do) and is downloaded the first time.
PageScroll {
    id: page

    // Read again whenever the list or a download changes. Both are read as
    // part of the value: compiled ahead of time, a line that only mentions
    // them (`Keyboard.layouts;`) is dropped, and with it the update.
    readonly property var methods: Keyboard.layouts.length >= 0 && (Keyboard.downloading || !Keyboard.downloading)
        ? Keyboard.methods() : []

    // Each method is fetched the first time it is added; until then its
    // entry in the keyboard list types plain US English.
    StatusCard {
        visible: Keyboard.methodMissing || Keyboard.downloading
        iconName: "keyboard"
        warning: !Keyboard.downloading
        spinning: Keyboard.downloading
        title: Keyboard.downloading ? Keyboard.downloadStep : qsTr("A typing method needs a download")
        description: Keyboard.downloading ? qsTr("This takes a minute.")
            : Keyboard.downloadError.length > 0 ? Keyboard.downloadError
            : qsTr("Loomra OS downloads it once, then Windows key + Space switches to it.")

        UI.Button {
            visible: !Keyboard.downloading
            kind: "primary"
            text: qsTr("Download")
            onClicked: Keyboard.download()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10

        SectionTitle {
            Layout.fillWidth: true
            text: qsTr("Typing methods")
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("For languages typed on the English keys. Add one and Windows key + Space switches to it, like any keyboard layout.")
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: page.methods

                    UI.SettingRow {
                        id: methodRow
                        required property var modelData
                        iconName: "keyboard"
                        title: modelData.name
                        description: modelData.detail
                        status: modelData.added ? (modelData.ready ? qsTr("Added") : qsTr("Needs a download")) : ""
                        statusColor: modelData.added && modelData.ready ? UI.Style.accentText : UI.Style.inkMuted

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            text: methodRow.modelData.added ? qsTr("Remove") : qsTr("Add")
                            enabled: !Keyboard.downloading
                            Accessible.name: methodRow.modelData.added ? qsTr("Remove %1").arg(methodRow.modelData.name)
                                : qsTr("Add %1").arg(methodRow.modelData.name)
                            onClicked: methodRow.modelData.added ? Keyboard.removeMethod(methodRow.modelData.method)
                                : Keyboard.addMethod(methodRow.modelData.method)
                        }
                    }
                }
            }
        }
    }
}
