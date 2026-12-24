import QtQuick
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// The nine folder colours of the Fluent icons Loomra OS draws its folders
// from, as discs like the accent picker's. Picking one switches to the small
// icon theme with folders in that colour (System.setFolderColour). The tenth
// is any colour, from the colour picker (System.setFolderCustomColour).
Row {
    id: picker

    property int size: 32

    readonly property var colours: [
        { id: "yellow", colour: "#ffcb52", name: qsTr("Yellow") },
        { id: "orange", colour: "#ff9c33", name: qsTr("Orange") },
        { id: "red", colour: "#ff6666", name: qsTr("Red") },
        { id: "pink", colour: "#ff5c93", name: qsTr("Pink") },
        { id: "purple", colour: "#dc63ee", name: qsTr("Purple") },
        { id: "blue", colour: "#198ee6", name: qsTr("Blue") },
        { id: "teal", colour: "#32c8ba", name: qsTr("Teal") },
        { id: "green", colour: "#67cb6b", name: qsTr("Green") },
        { id: "grey", colour: "#808080", name: qsTr("Grey") }
    ]

    function nameOf(id) {
        const found = colours.find(c => c.id === id);
        return found ? found.name : String(id).startsWith("custom-") ? qsTr("Your own colour") : "";
    }

    spacing: 12
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Folder colour")

    Repeater {
        model: picker.colours

        T.AbstractButton {
            id: swatch

            required property var modelData
            readonly property bool selected: System.folderColour === modelData.id

            width: picker.size
            height: picker.size
            padding: 0
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.name
            Accessible.checked: selected
            onClicked: System.setFolderColour(modelData.id)

            background: Rectangle {
                radius: width / 2
                color: swatch.down ? Qt.darker(swatch.modelData.colour, 1.08)
                     : swatch.hovered ? Qt.lighter(swatch.modelData.colour, 1.08)
                     : swatch.modelData.colour
                Behavior on color {
                    ColorAnimation { duration: UI.Style.hoverDuration }
                }

                Rectangle {
                    visible: swatch.selected
                    anchors.fill: parent
                    anchors.margins: -5
                    radius: width / 2
                    color: "transparent"
                    border.width: 2
                    border.color: swatch.modelData.colour
                }

                UI.FocusRing {
                    visible: swatch.visualFocus
                    anchors.margins: swatch.selected ? -8 : -4
                    targetRadius: width / 2
                }
            }

            UI.Tooltip {
                text: swatch.modelData.name
                visible: swatch.hovered
            }
        }
    }

    CustomColourSwatch {
        size: picker.size
        colour: System.folderCustomColour.valid ? System.folderCustomColour : "#ffcb52"
        chosen: System.folderCustomColour.valid
        onClicked: chooser.show(System.folderCustomColour.valid ? System.folderCustomColour : "#ffcb52")
    }

    ColourPickerDialog {
        id: chooser
        title: qsTr("Your own folder colour")
        onPicked: colour => System.setFolderCustomColour(colour)
    }
}
