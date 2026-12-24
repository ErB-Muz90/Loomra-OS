pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// The newest note in Loomra OS Notes: its title, then its first lines, with
// a box before each checklist line, ticked when done (model .w-notes). A
// click opens Notes.
EdgeWidget {
    id: widget

    readonly property int most: strip ? 3 : 4

    title: qsTr("Notes")
    iconName: "note"
    available: note.available
    stripWidth: 210
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    LatestNote {
        id: note
        // Notes are read and followed only while someone could see them.
        active: widget.visible
    }

    MouseArea {
        x: -widget.leftPadding
        y: -widget.topPadding
        width: widget.width
        height: widget.height
        enabled: !widget.editing
        cursorShape: Qt.PointingHandCursor
        onClicked: note.open()
    }

    Column {
        id: column
        width: parent.width
        spacing: widget.strip ? 2 : widget.spacing

        EdgeHeading {
            width: parent.width
            text: widget.title
            iconName: widget.iconName
        }

        // The model lists the newest note's lines under the heading; the
        // title stands in only for a note with nothing else in it.
        UI.Label {
            width: parent.width
            visible: note.empty || note.lines.length === 0
            size: 13
            font.weight: UI.Style.weightMedium
            text: note.empty ? qsTr("No notes yet") : note.title
        }

        UI.Label {
            visible: note.empty
            width: parent.width
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            text: qsTr("Notes you write in Notes show here.")
        }

        Repeater {
            model: note.lines.slice(0, widget.most)

            Item {
                id: line
                required property var modelData
                readonly property bool box: modelData.kind === "todo" || modelData.kind === "done"
                readonly property bool done: modelData.kind === "done"
                width: column.width
                // The model's 1.5 line height, a little closer in the strip so
                // the title and two lines fit under the heading.
                height: Math.round(UI.Style.px(13) * (widget.strip ? 1.3 : 1.5))

                Rectangle {
                    id: mark
                    visible: line.box
                    anchors.verticalCenter: parent.verticalCenter
                    width: 9
                    height: 9
                    radius: 3
                    color: line.done ? UI.Style.accent : "transparent"
                    border.width: line.done ? 0 : 1.5
                    // The model's box is a thin line in its muted ink.
                    border.color: Qt.alpha(UI.Style.ink, 0.5)
                }

                Rectangle {
                    id: dot
                    visible: line.modelData.kind === "bullet"
                    anchors.verticalCenter: parent.verticalCenter
                    x: 2
                    width: 5
                    height: 5
                    radius: 2.5
                    color: UI.Style.inkMuted
                }

                UI.Label {
                    anchors.left: parent.left
                    anchors.leftMargin: line.box ? 17 : line.modelData.kind === "bullet" ? 13 : 0
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    color: line.done ? UI.Style.inkMuted : UI.Style.ink
                    font.strikeout: line.done
                    text: line.modelData.text
                }
            }
        }
    }
}
