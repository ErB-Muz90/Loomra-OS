import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Startup, after Windows 11's Settings > Apps > Startup: apps that start
// when you sign in, each with its switch. Parts of the desktop itself are
// not listed, so nothing here can break the desktop. Any installed app can
// be added to the list, and taken off again.
PageScroll {
    id: page

    Component.onCompleted: StartupApps.reload()

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("Apps can start when you sign in. Fewer apps at the start means the desktop is ready sooner.")
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            Repeater {
                model: StartupApps.apps

                UI.SettingRow {
                    required property var modelData
                    themeIcon: modelData.icon.length > 0 ? modelData.icon : "application-x-executable"
                    title: modelData.name
                    description: modelData.description
                    status: modelData.enabled ? qsTr("On") : qsTr("Off")

                    UI.Button {
                        visible: modelData.added
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove %1").arg(modelData.name)
                        onClicked: StartupApps.remove(modelData.file)
                    }

                    UI.Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: modelData.enabled
                        Accessible.name: modelData.name
                        onToggled: StartupApps.setEnabled(modelData.file, checked)
                    }
                }
            }

            UI.SettingRow {
                visible: StartupApps.apps.length === 0
                iconName: "startup"
                title: qsTr("No apps start when you sign in")
                description: qsTr("Apps that offer to start with Loomra OS appear here, each with a switch. Add an app to start one yourself.")
            }
        }
    }

    UI.Button {
        text: qsTr("Add an app")
        iconName: "plus"
        onClicked: addDialog.open()
    }

    UI.Dialog {
        id: addDialog
        title: qsTr("Add an app to start when you sign in")
        size: "large"

        onOpened: {
            search.text = "";
            search.forceActiveFocus();
        }

        AppsModel {
            id: apps
        }

        UI.SearchField {
            id: search
            Layout.fillWidth: true
            placeholderText: qsTr("Search apps")
            onTextChanged: apps.filter = text
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.preferredHeight: 360
            clip: true
            model: apps
            boundsBehavior: Flickable.StopAtBounds

            delegate: UI.SettingRow {
                required property string name
                required property string appIcon
                required property string appId
                width: ListView.view.width
                themeIcon: appIcon.length > 0 ? appIcon : "application-x-executable"
                title: name
                chevron: true
                onClicked: {
                    StartupApps.add(appId);
                    addDialog.close();
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: apps.count === 0
            text: qsTr("No apps match")
            color: UI.Style.inkMuted
        }

        buttons: [
            UI.Button {
                text: qsTr("Cancel")
                onClicked: addDialog.close()
            }
        ]
    }
}
