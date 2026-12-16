import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// One kind of access (camera, microphone, location, files, internet) and
// the apps from the Store that have it, after Windows 11's camera and
// microphone pages: a switch per app. Files lists each folder an app asked
// for. Changes reach an app the next time it opens.
PageScroll {
    id: page

    // Read once: the window's current page moves on before this one goes.
    property string kind: "camera"

    readonly property var copy: ({
        "camera": { icon: "camera", intro: qsTr("Apps that asked to use your camera. Turn one off and it can't see through the camera, even while open."), empty: qsTr("No apps have asked to use your camera.") },
        "microphone": { icon: "mic", intro: qsTr("Apps that can play sound. Turning one off here stops it hearing your microphone, and it still plays sound."), empty: qsTr("No apps have asked to use your microphone.") },
        "location": { icon: "location", intro: qsTr("Apps that can use where this computer is. Each one asks you first, unless you choose here."), empty: qsTr("No apps have asked for your location.") },
        "files": { icon: "folder", intro: qsTr("Apps that can open your folders without asking. Turned off, an app can still open a file you choose for it."), empty: qsTr("No apps can open your folders without asking.") },
        "network": { icon: "globe", intro: qsTr("Apps that can go online. An app without the internet still works with your own files."), empty: qsTr("No apps from the Store yet.") }
    })[kind]

    property var rows: []
    property var recent: []

    Connections {
        target: AppAccess
        function onChanged() {
            page.rows = AppAccess.apps(page.kind);
            if (page.kind === "location") {
                page.recent = AppAccess.recentLocation();
            }
        }
        function onRecentChanged() {
            if (page.kind === "location") {
                page.recent = AppAccess.recentLocation();
            }
        }
    }

    Component.onCompleted: {
        kind = ({ "camera": "camera", "microphone": "microphone", "location": "location", "appfiles": "files", "appnetwork": "network" })[
            Navigator.window ? Navigator.window.currentId : ""] || "camera";
        AppAccess.reload();
    }

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("%1 Changes apply the next time the app opens.").arg(page.copy.intro)
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    StatusCard {
        visible: page.kind === "location" && !System.locationServices
        iconName: "location"
        title: qsTr("Location is off")
        description: qsTr("This computer has no location service, so no app can find where it is.")
    }

    // Off stops every app at once, also any already following the
    // location, as Windows' "Location services" switch does.
    UI.Card {
        Layout.fillWidth: true
        visible: page.kind === "location" && System.locationServices

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "location"
                title: qsTr("Location services")
                description: qsTr("Works out where this computer is from the Wi-Fi networks nearby, through beaconDB, only for the apps you allow.")
                status: AppAccess.locationOn ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: AppAccess.locationOn
                    Accessible.name: qsTr("Location services")
                    onToggled: AppAccess.locationOn = checked
                }
            }
        }
    }

    // Windows 11's "Recent activity": which apps were given the location in
    // the last day, and when.
    ColumnLayout {
        Layout.fillWidth: true
        visible: page.kind === "location" && System.locationServices
        spacing: 10

        SectionTitle {
            text: qsTr("Recent activity")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                UI.SettingRow {
                    iconName: page.recent.length ? "history" : "location"
                    title: page.recent.length ? qsTr("Apps that used your location in the last 24 hours")
                        : qsTr("No apps have used your location in the last 24 hours")

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: page.recent.length > 0
                        text: qsTr("Clear")
                        Accessible.name: qsTr("Clear recent activity")
                        onClicked: AppAccess.clearRecentLocation()
                    }
                }

                Repeater {
                    model: page.recent

                    UI.SettingRow {
                        required property var modelData
                        themeIcon: modelData.icon
                        iconName: "location"
                        title: modelData.name
                        description: modelData.when
                    }
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.kind !== "files"

        Column {
            width: parent.width

            Repeater {
                model: page.kind !== "files" ? page.rows : []

                UI.SettingRow {
                    id: appRow
                    required property var modelData
                    themeIcon: modelData.icon
                    title: modelData.name
                    status: modelData.allowed ? qsTr("On") : qsTr("Off")

                    UI.Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: appRow.modelData.allowed
                        // Kept as it is for when location services are back,
                        // but nothing to change until then, as on Windows.
                        locked: page.kind === "location" && (!System.locationServices || !AppAccess.locationOn)
                        lockedReason: !System.locationServices ? qsTr("This computer has no location service")
                            : qsTr("Location services are off")
                        Accessible.name: appRow.modelData.name
                        onToggled: AppAccess.set(appRow.modelData.id, appRow.modelData.token, checked)
                    }
                }
            }

            UI.SettingRow {
                visible: page.rows.length === 0
                iconName: page.copy.icon
                title: page.copy.empty
            }
        }
    }

    Repeater {
        model: page.kind === "files" ? page.rows : []

        UI.Card {
            id: appCard
            required property var modelData
            Layout.fillWidth: true

            Column {
                width: parent.width

                UI.SettingRow {
                    themeIcon: appCard.modelData.icon
                    title: appCard.modelData.name
                }

                Repeater {
                    model: appCard.modelData.items

                    UI.SettingRow {
                        id: folderRow
                        required property var modelData
                        iconName: "folder"
                        title: modelData.label
                        status: modelData.allowed ? qsTr("On") : qsTr("Off")

                        UI.Toggle {
                            anchors.verticalCenter: parent.verticalCenter
                            checked: folderRow.modelData.allowed
                            Accessible.name: qsTr("%1, %2").arg(appCard.modelData.name).arg(folderRow.modelData.label)
                            onToggled: AppAccess.set(appCard.modelData.id, folderRow.modelData.token, checked)
                        }
                    }
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.kind === "files" && page.rows.length === 0

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "folder"
                title: page.copy.empty
            }
        }
    }
}
