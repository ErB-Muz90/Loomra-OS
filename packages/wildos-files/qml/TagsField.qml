pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import WildOS.UI as UI

// Tags as chips, with a box after them for adding more. Enter, a comma or
// a semicolon adds what was typed, as Windows separates tags with
// semicolons; tags already used in the folder are suggested underneath.
Rectangle {
    id: field

    property var tags: []
    property bool editable: false
    property string placeholder: qsTr("Add a tag")
    // Called once when the box is first used: the tags to suggest.
    property var suggest: () => []
    property var known: null
    property var matches: []
    property int suggestion: -1
    signal added(string tag)
    signal removed(string tag)

    implicitWidth: 240
    implicitHeight: Math.max(UI.Style.controlHeight, flow.implicitHeight + 10)
    radius: UI.Style.radiusSm
    color: editable ? UI.Style.surfaceSunken : "transparent"
    border.width: editable ? 1 : 0
    border.color: UI.Style.borderField

    UI.FieldFocusBar {
        shown: field.editable && input.activeFocus
        radius: field.radius
        color: UI.Style.accent
    }

    function commit() {
        const text = input.text.replace(/[;,]/g, " ").trim();
        const pick = suggestion >= 0 && suggestion < matches.length ? matches[suggestion] : text;
        input.text = "";
        matches = [];
        suggestion = -1;
        if (pick.length > 0 && !tags.some(t => t.toLowerCase() === pick.toLowerCase())) {
            field.added(pick);
        }
    }

    function refresh() {
        if (known === null) {
            known = suggest();
        }
        const typed = input.text.trim().toLowerCase();
        matches = typed.length === 0 ? [] : known.filter(t => t.toLowerCase().startsWith(typed) && !field.tags.includes(t)).slice(0, 8);
        suggestion = -1;
    }

    Flow {
        id: flow
        x: field.editable ? 6 : 0
        y: 5
        width: field.width - x * 2
        spacing: 4

        Repeater {
            model: field.tags

            delegate: Rectangle {
                id: chip

                required property string modelData

                height: 22
                width: chipRow.implicitWidth + 16
                radius: 11
                color: UI.Style.accentChip
                border.width: 1
                border.color: UI.Style.accentBorder

                Row {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 4

                    UI.Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: chip.modelData
                        size: 12
                        color: UI.Style.accentText
                    }

                    T.AbstractButton {
                        visible: field.editable
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14
                        height: 14
                        focusPolicy: Qt.NoFocus
                        Accessible.name: qsTr("Remove %1").arg(chip.modelData)
                        onClicked: field.removed(chip.modelData)

                        contentItem: UI.Icon {
                            name: "close"
                            size: 10
                            strokeWidth: 2.2
                            color: UI.Style.accentText
                        }
                    }
                }
            }
        }

        TextInput {
            id: input
            visible: field.editable
            width: Math.max(90, Math.min(flow.width, contentWidth + 8))
            height: 22
            verticalAlignment: TextInput.AlignVCenter
            color: UI.Style.inkField
            selectionColor: UI.Style.textSelection
            selectedTextColor: UI.Style.ink
            font.family: UI.Style.fontFamily
            font.pixelSize: UI.Style.px(13)
            clip: true
            selectByMouse: true
            maximumLength: 120
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Tags")
            onTextEdited: {
                if (/[;,]/.test(text)) {
                    field.commit();
                } else {
                    field.refresh();
                }
            }
            onAccepted: field.commit()
            onActiveFocusChanged: if (!activeFocus && text.trim().length > 0) field.commit()
            Keys.onDownPressed: field.suggestion = Math.min(field.matches.length - 1, field.suggestion + 1)
            Keys.onUpPressed: field.suggestion = Math.max(-1, field.suggestion - 1)
            Keys.onPressed: event => {
                // Backspace in an empty box takes the last tag away, as in
                // other tag boxes.
                if (event.key === Qt.Key_Backspace && text.length === 0 && field.tags.length > 0) {
                    field.removed(field.tags[field.tags.length - 1]);
                    event.accepted = true;
                }
            }

            UI.Label {
                visible: input.text.length === 0 && !input.activeFocus && field.tags.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: field.placeholder
                size: 13
                color: UI.Style.inkPlaceholder
            }
        }

        UI.Label {
            visible: !field.editable && field.tags.length === 0
            text: field.placeholder
            color: UI.Style.inkMuted
        }
    }

    MouseArea {
        anchors.fill: parent
        z: -1
        enabled: field.editable
        cursorShape: Qt.IBeamCursor
        onClicked: input.forceActiveFocus()
    }

    T.Popup {
        y: field.height + 4
        width: Math.max(180, field.width)
        implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
        padding: 6
        visible: field.matches.length > 0 && input.activeFocus
        closePolicy: T.Popup.NoAutoClose

        background: UI.BoxShadow {
            radius: UI.Style.radiusMd
            surfaceColor: UI.Style.glassMenu
            borderWidth: 1
            borderColor: UI.Style.borderMenu
            color: UI.Style.shadowMenu
            verticalOffset: 12
            blur: 1.0
            blurMax: 32
        }

        contentItem: Column {
            spacing: 2
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Suggested tags")

            Repeater {
                model: field.matches

                delegate: T.AbstractButton {
                    id: option

                    required property string modelData
                    required property int index

                    width: parent ? parent.width : 0
                    implicitHeight: Metrics.fit(UI.Style.menuItemHeight, 13)
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData
                    onClicked: {
                        field.suggestion = index;
                        field.commit();
                    }

                    background: Rectangle {
                        radius: UI.Style.radiusMenuRow
                        color: option.down ? UI.Style.surfacePressed : option.index === field.suggestion || option.hovered ? UI.Style.surfaceHover : "transparent"
                    }

                    contentItem: UI.Label {
                        leftPadding: 10
                        verticalAlignment: Text.AlignVCenter
                        text: option.modelData
                    }
                }
            }
        }
    }
}
