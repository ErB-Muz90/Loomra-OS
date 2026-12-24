import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Personalisation > Desktop icons, Windows' Desktop icon settings: which of
// the icons Loomra OS puts on the desktop are shown. Files and shortcuts in
// the Desktop folder are not affected; Show icons on the desktop's View
// menu hides those too.
PageScroll {
    id: page

    Component.onCompleted: System.readDesktopIcons()

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("Choose which of these icons are on the desktop. Your own files and shortcuts there always show; to hide everything, right-click the desktop and turn off Show icons under View.")
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            Repeater {
                model: [
                    { key: "computer", icon: "computer", title: qsTr("This computer"), description: qsTr("Your drives, and the USB sticks and phones you plug in") },
                    { key: "home", icon: "home", title: qsTr("Your files"), description: qsTr("Your home folder, with Documents, Downloads and Pictures") },
                    { key: "bin", icon: "bin", title: qsTr("Recycle Bin"), description: qsTr("What you delete, until you empty it") }
                ]

                UI.SettingRow {
                    id: iconRow
                    required property var modelData
                    readonly property bool shown: System.desktopIcons[modelData.key] !== false
                    title: modelData.title
                    description: modelData.description
                    status: shown ? qsTr("On") : qsTr("Off")
                    leading: PathIcon {
                        name: iconRow.modelData.icon
                        size: 20
                    }

                    UI.Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: iconRow.shown
                        Accessible.name: iconRow.modelData.title
                        onToggled: System.setDesktopIcon(iconRow.modelData.key, checked)
                    }
                }
            }
        }
    }
}
