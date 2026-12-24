import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// Choosing the system font: every text face on this computer, each name
// drawn in its own font as Windows' font lists do, with a search. Nothing
// changes until Apply, because the whole desktop redraws in the new font,
// this dialog included.
UI.Dialog {
    id: dialog

    property string picked
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var matches: query.length === 0 ? Fonts.uiFamilies
        : Fonts.uiFamilies.filter(f => f.toLowerCase().includes(query))

    function start() {
        picked = System.fontFamily;
        search.text = "";
        // Fonts installed since the page opened, from Files or a browser.
        Fonts.reload();
        open();
        list.positionViewAtIndex(Math.max(0, matches.indexOf(picked)), ListView.Center);
        search.forceActiveFocus();
    }

    size: "large"
    title: qsTr("Choose a font")
    text: qsTr("Menus, windows and text in Loomra OS and your other apps use this font. Text size stays as it is.")

    UI.SearchField {
        id: search
        Layout.fillWidth: true
        placeholderText: qsTr("Search fonts")
        Accessible.name: qsTr("Search fonts")
        onDownPressed: list.forceActiveFocus()
        // The field takes Escape for itself, to clear the search first; with
        // nothing typed it closes the picker without changing the font.
        onEscapePressed: dialog.close()
    }

    UI.Card {
        Layout.fillWidth: true
        implicitHeight: 340

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            model: dialog.matches
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            currentIndex: dialog.matches.indexOf(dialog.picked)
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Fonts")
            T.ScrollBar.vertical: UI.ScrollBar {}

            delegate: T.ItemDelegate {
                id: entry
                required property string modelData
                required property int index
                readonly property bool chosen: modelData === dialog.picked

                width: ListView.view.width - 8
                // Room for the tallest common faces (CJK, Display cuts) at
                // the largest text size, so none is cut at the top.
                implicitHeight: Math.max(44, name.implicitHeight + 16)
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData
                Accessible.role: Accessible.RadioButton
                Accessible.checked: chosen
                onClicked: dialog.picked = modelData
                onDoubleClicked: {
                    dialog.picked = modelData;
                    dialog.apply();
                }

                background: Rectangle {
                    radius: UI.Style.radiusSm
                    color: entry.chosen ? UI.Style.surfaceSelected : entry.hovered ? UI.Style.surfaceHover : "transparent"

                    Rectangle {
                        visible: entry.chosen
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 3
                        height: 16
                        radius: 1.5
                        color: UI.Style.accent
                    }
                }

                contentItem: RowLayout {
                    spacing: 12

                    // The family's own name in the family, at a size where
                    // its character shows; the tracking is Albert Sans' own.
                    UI.Label {
                        id: name
                        Layout.fillWidth: true
                        Layout.leftMargin: 12
                        text: entry.modelData
                        size: 17
                        font.family: entry.modelData
                        font.letterSpacing: 0
                        tipWhenTruncated: false
                    }

                    UI.Label {
                        visible: entry.modelData === System.defaultFontFamily
                        Layout.rightMargin: 12
                        text: qsTr("Loomra OS default")
                        size: 12
                        color: UI.Style.inkMuted
                    }
                }
            }
        }

        UI.Label {
            anchors.centerIn: parent
            visible: dialog.matches.length === 0
            text: Fonts.uiFamilies.length === 0 ? qsTr("Looking for fonts") : qsTr("No fonts match")
            color: UI.Style.inkMuted
        }
    }

    function apply() {
        if (picked.length > 0 && picked !== System.fontFamily) {
            System.setFontFamily(picked);
        }
        close();
    }

    buttons: [
        UI.Button {
            text: qsTr("Apply")
            kind: "primary"
            enabled: dialog.picked.length > 0 && dialog.picked !== System.fontFamily
            onClicked: dialog.apply()
        },
        UI.Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        }
    ]
}
