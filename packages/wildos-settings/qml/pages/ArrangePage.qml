import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Arrange windows automatically: each desktop on each screen can have a
// layout its windows fill without overlapping, or be arranged by hand.
// Arranging (src/arranging.cpp) talks to wildos-shell's wildos_tiling KWin
// plugin, which moves the windows as soon as a layout is picked.
PageScroll {
    id: page

    Component.onCompleted: Arranging.refresh()

    readonly property var titles: ({
        "Off": qsTr("Arrange by hand"),
        "MasterStack": qsTr("Main and side"),
        "Columns": qsTr("Columns"),
        "CenterTile": qsTr("Centre focus"),
        "Stacked": qsTr("Stacked"),
        "Monocle": qsTr("One at a time"),
        "AutoGrid": qsTr("Grid"),
        "Emerge": qsTr("Scrolling strip")
    })
    readonly property var explanations: ({
        "MasterStack": qsTr("One large window on the left, the rest stacked on the right"),
        "Columns": qsTr("Up to three columns side by side, then windows share a column"),
        "CenterTile": qsTr("The main window in the middle, the rest at both sides"),
        "Stacked": qsTr("Full width windows one above another, for a tall screen"),
        "Monocle": qsTr("Every window fills the screen; switch between them with the keys"),
        "AutoGrid": qsTr("Every window the same size, in a grid that grows as you open more"),
        "Emerge": qsTr("Each window a column on a strip wider than the screen. Opening one never squeezes the others. The view slides to the window you're in")
    })

    // Every desktop on every screen, as { desktopId, output, title }.
    readonly property var areas: {
        const screens = Qt.application.screens;
        const list = [];
        for (const d of Desktops.desktops) {
            for (const s of screens) {
                const screenName = s.model.length > 0 ? s.model : s.name;
                list.push({
                    desktopId: d.id,
                    output: s.name,
                    title: screens.length > 1 ? qsTr("%1 on %2").arg(d.name).arg(screenName) : d.name
                });
            }
        }
        return list;
    }

    readonly property string hereScreen: page.Window.window && page.Window.window.screen ? page.Window.window.screen.name
        : (Qt.application.screens.length > 0 ? Qt.application.screens[0].name : "")

    function turnOn() {
        if (System.dockedWindows) {
            System.dockedWindows = false;
        }
        Arranging.setLayout(Desktops.current, page.hereScreen, Arranging.enabledLayouts[0]);
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "arrange"
                title: qsTr("Arrange windows automatically")
                description: qsTr("Windows fill the screen side by side without overlapping, in the layout you pick. Each desktop can have its own layout.")
                status: Arranging.on ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: Arranging.on
                    Accessible.name: qsTr("Arrange windows automatically")
                    onToggled: checked ? page.turnOn() : Arranging.turnOff()
                }

                below: UI.Label {
                    visible: System.dockedWindows || !Arranging.running
                    width: parent ? parent.width : implicitWidth
                    wrapMode: Text.WordWrap
                    text: !Arranging.running ? qsTr("Sign out and back in once to start arranging windows. What you choose here is kept until then.")
                        : qsTr("Turning this on turns Docked windows off.")
                    size: 12
                    color: UI.Style.inkMuted
                }
            }
        }
    }

    SectionTitle {
        Layout.fillWidth: true
        visible: page.areas.length > 0
        text: qsTr("Layout for each desktop")
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.areas.length > 0

        Column {
            width: parent.width

            Repeater {
                model: page.areas

                UI.SettingRow {
                    id: areaRow
                    required property var modelData
                    width: parent.width
                    iconName: "desktop"
                    title: modelData.title

                    UI.ComboBox {
                        id: picker
                        anchors.verticalCenter: parent.verticalCenter
                        Accessible.name: areaRow.modelData.title
                        model: ["Off"].concat(Arranging.allLayouts()).map(k => ({ value: k, text: page.titles[k] }))
                        property string choice: {
                            Arranging.revision;
                            return Arranging.layoutFor(areaRow.modelData.desktopId, areaRow.modelData.output);
                        }
                        currentIndex: Math.max(0, model.findIndex(o => o.value === choice))
                        onActivated: index => {
                            if (model[index].value !== "Off" && System.dockedWindows) {
                                System.dockedWindows = false;
                            }
                            Arranging.setLayout(areaRow.modelData.desktopId, areaRow.modelData.output, model[index].value);
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10

        SectionTitle {
            Layout.fillWidth: true
            text: qsTr("Layouts")
        }

        UI.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Windows key + Shift + Space steps the desktop you're on through the ticked layouts, then back to arranging by hand.")
            color: UI.Style.inkMuted
            size: 12
        }

        GridLayout {
            Layout.fillWidth: true
            columns: page.width > 760 ? 3 : 2
            columnSpacing: 10
            rowSpacing: 10

            Repeater {
                model: Arranging.allLayouts()

                UI.ChoiceCard {
                    id: layoutCard
                    required property string modelData
                    // The scrolling strip takes a whole row, as everywhere.
                    readonly property bool wide: modelData === "Emerge"
                    Layout.fillWidth: true
                    Layout.preferredWidth: wide ? 3 : 1
                    Layout.columnSpan: wide ? parent.columns : 1
                    exclusive: false
                    showIndicator: true
                    checkable: false
                    checked: Arranging.enabledLayouts.indexOf(modelData) >= 0
                    title: page.titles[modelData]
                    description: page.explanations[modelData]
                    Accessible.name: page.titles[modelData]
                    onClicked: Arranging.setLayoutEnabled(modelData, !checked)

                    UI.LayoutPicture {
                        implicitWidth: layoutCard.wide ? 2 * 84 + 8 : 84
                        kind: layoutCard.modelData
                        highlighted: layoutCard.checked
                    }
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                title: qsTr("Scrolling strip runs")
                description: qsTr("Up and down suits a tall screen, or extra windows on a desktop you already scroll sideways between")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Scrolling strip runs")
                    model: [
                        { value: "Auto", text: qsTr("With the screen") },
                        { value: "Sideways", text: qsTr("Sideways") },
                        { value: "UpAndDown", text: qsTr("Up and down") }
                    ]
                    currentIndex: Math.max(0, model.findIndex(o => o.value === Arranging.stripDirection))
                    onActivated: index => Arranging.stripDirection = model[index].value
                }
            }

            UI.SettingRow {
                title: qsTr("Gaps between windows")
                description: qsTr("Leave a little of the wallpaper showing between arranged windows.")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: Arranging.gaps
                    Accessible.name: qsTr("Gaps between windows")
                    onToggled: Arranging.gaps = checked
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10

        SectionTitle {
            Layout.fillWidth: true
            text: qsTr("Apps that always float")
        }

        UI.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("These apps keep their own size and place on arranged desktops. Dialogs, Windows mode apps and windows kept on top always float.")
            color: UI.Style.inkMuted
            size: 12
        }

        UI.Card {
            Layout.fillWidth: true
            visible: Arranging.floatApps.length > 0

            Column {
                width: parent.width

                Repeater {
                    model: Arranging.floatApps

                    UI.SettingRow {
                        id: floatRow
                        required property string modelData
                        width: parent.width
                        themeIcon: floatApps.iconOf(modelData) || "application-x-executable"
                        title: floatApps.nameOf(modelData) || modelData

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Remove")
                            onClicked: Arranging.removeFloatApp(floatRow.modelData)
                        }
                    }
                }
            }
        }

        UI.Button {
            text: qsTr("Add an app")
            iconName: "plus"
            onClicked: addDialog.open()
        }
    }

    AppsModel {
        id: floatApps
    }

    UI.Dialog {
        id: addDialog
        title: qsTr("Add an app that always floats")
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
                    Arranging.addFloatApp(appId);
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

    SectionTitle {
        Layout.fillWidth: true
        text: qsTr("Keys")
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            Repeater {
                model: [
                    { title: qsTr("Next layout, then back to arranging by hand"), keys: ["Super", "Shift", "Space"] },
                    { title: qsTr("Move the window one place left or right"), keys: ["Super", "Left / Right"] },
                    { title: qsTr("Go to the window on the left or right"), keys: ["Super", "Alt", "Left / Right"] },
                    { title: qsTr("Make the window the main one"), keys: ["Super", "Shift", "Enter"] },
                    { title: qsTr("Make the main part narrower or wider"), keys: ["Super", "Ctrl", "Shift", "Left / Right"] },
                    { title: qsTr("Take the window out of the layout, or put it back"), keys: ["Super", "Shift", "F"] },
                    { title: qsTr("Go along the scrolling strip"), keys: ["Super", qsTr("Mouse wheel")] },
                    { title: qsTr("Go along the scrolling strip on a touchpad"), keys: [qsTr("Three fingers along the strip")] }
                ]

                UI.SettingRow {
                    id: keyRow
                    required property var modelData
                    width: parent.width
                    title: modelData.title

                    UI.ShortcutKeys {
                        anchors.verticalCenter: parent.verticalCenter
                        keys: keyRow.modelData.keys
                    }
                }
            }
        }
    }
}
