import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// The six layouts arranged windows can take, three across, with the one in
// use filled with the accent as a switched-on Quick Settings tile is, and
// "Arrange by hand" under them. The taskbar's arrange flyout and Quick
// Settings' arrange page (ArrangeWindows.dc, board 1).
ColumnLayout {
    id: chooser

    // MasterStack, Columns, ... or Off.
    property string current: "Off"
    property bool showByHand: true

    // The layout picked, or "Off" for arranging by hand.
    signal chosen(string kind)

    // The scrolling strip takes a whole row under the other six, its
    // picture as wide as the row, so the strip reads as a strip.
    readonly property var kinds: ["MasterStack", "Columns", "CenterTile", "Stacked", "Monocle", "AutoGrid", "Emerge"]
    readonly property var titles: ({
        "MasterStack": qsTr("Main and side"),
        "Columns": qsTr("Columns"),
        "CenterTile": qsTr("Centre focus"),
        "Stacked": qsTr("Stacked"),
        "Monocle": qsTr("One at a time"),
        "AutoGrid": qsTr("Grid"),
        "Emerge": qsTr("Scrolling strip"),
        "Off": qsTr("Arrange by hand")
    })

    spacing: 8

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        columnSpacing: 8
        rowSpacing: 8

        Repeater {
            model: chooser.kinds

            T.AbstractButton {
                id: tile
                required property string modelData
                readonly property bool on: chooser.current === modelData
                readonly property bool wide: modelData === "Emerge"

                Layout.fillWidth: true
                Layout.preferredWidth: wide ? 3 : 1
                Layout.columnSpan: wide ? 3 : 1
                implicitHeight: column.implicitHeight + 19
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: chooser.titles[modelData]
                Accessible.checkable: true
                Accessible.checked: on
                onClicked: chooser.chosen(modelData)

                background: Rectangle {
                    radius: 14
                    color: tile.on ? (tile.down ? Style.accentPressed : tile.hovered ? Style.accentHover : Style.accent)
                        : tile.down ? Style.tone(0.16) : tile.hovered ? Style.tone(0.12) : Style.surfaceTile
                    Behavior on color {
                        ColorAnimation { duration: Style.hoverDuration }
                    }

                    FocusRing {
                        visible: tile.visualFocus
                        targetRadius: 14
                    }
                }

                ColumnLayout {
                    id: column
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 10
                    width: parent.width - 16
                    spacing: 7

                    LayoutPicture {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: tile.wide ? 2 * 84 + 8 : 84
                        Layout.preferredHeight: 48
                        kind: tile.modelData
                        onAccent: tile.on
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: chooser.titles[tile.modelData]
                        size: 12
                        font.weight: tile.on ? Style.weightSemiBold : Style.weightMedium
                        color: tile.on ? Style.textOnAccent : Style.ink
                    }
                }
            }
        }
    }

    T.AbstractButton {
        id: byHand
        visible: chooser.showByHand
        Layout.fillWidth: true
        Layout.topMargin: 2
        implicitHeight: 44
        hoverEnabled: true
        Accessible.role: Accessible.Button
        Accessible.name: chooser.titles.Off
        onClicked: chooser.chosen("Off")

        background: Rectangle {
            radius: 12
            color: byHand.down ? Style.surfacePressed : byHand.hovered ? Style.surfaceHover : Style.surfaceHoverClear

            FocusRing {
                visible: byHand.visualFocus
                targetRadius: 12
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 12

            Icon {
                name: "arrange-Off"
                size: 18
                color: Style.iconInk
            }

            Label {
                Layout.fillWidth: true
                text: chooser.titles.Off
                size: 14
            }
        }
    }
}
