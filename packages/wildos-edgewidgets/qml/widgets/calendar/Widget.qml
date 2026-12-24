pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// Today in Calendar (Loomra OS Mail): the big date number and weekday, how
// many events there are, then each event's time and name (model .w-cal).
// The strip puts the date beside two events. A click on an event opens it
// in Calendar; anywhere else opens Calendar at today.
EdgeWidget {
    id: widget

    readonly property int most: strip ? 2 : 4

    title: qsTr("Calendar")
    iconName: "calendar"
    available: events.available
    stripWidth: 250
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property date now: new Date()

    TodayEvents {
        id: events
    }

    // The date turns over at midnight; the minute tick is what moves it.
    Timer {
        running: true
        interval: 60000 - (Date.now() % 60000) + 50
        onTriggered: {
            widget.now = new Date();
            interval = 60000 - (widget.now.getTime() % 60000) + 50;
            restart();
        }
    }
    onAnimateChanged: {
        if (animate) {
            now = new Date();
        }
    }

    readonly property int count: events.events.length
    readonly property var shown: events.events.slice(0, most)
    readonly property string countText: !events.ready ? qsTr("Looking at today")
        : count === 0 ? qsTr("Nothing planned today")
        : count === 1 ? qsTr("1 event today") : qsTr("%1 events today").arg(count)

    MouseArea {
        x: -widget.leftPadding
        y: -widget.topPadding
        width: widget.width
        height: widget.height
        enabled: !widget.editing
        cursorShape: Qt.PointingHandCursor
        onClicked: events.open()
    }

    // The card: date and weekday over the events.
    Column {
        id: column
        visible: !widget.strip
        width: parent.width
        spacing: widget.spacing

        Row {
            spacing: 10

            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                size: 34
                font.weight: UI.Style.weightLight
                font.features: { "tnum": 1 }
                lineHeight: 0.9
                text: widget.now.getDate()
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0

                UI.Label {
                    size: 13
                    font.weight: UI.Style.weightMedium
                    text: EdgeLocale.dayName(widget.now.getDay(), Locale.LongFormat)
                }
                UI.Label {
                    size: widget.subSize
                    color: UI.Style.inkMuted
                    text: widget.countText
                }
            }
        }

        Repeater {
            model: widget.strip ? [] : widget.shown
            delegate: eventLine
        }
    }

    // The strip: the card's date line on the left, two events beside it.
    Row {
        visible: widget.strip
        width: parent.width
        height: parent.height
        spacing: 14

        Row {
            id: stripDate
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            UI.Label {
                id: stripNumber
                anchors.verticalCenter: parent.verticalCenter
                size: 34
                font.weight: UI.Style.weightLight
                font.features: { "tnum": 1 }
                lineHeight: 0.9
                text: widget.now.getDate()
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                // With events beside it the line gives way to them, as the
                // model's does; without any it takes the room.
                width: widget.count > 0 ? Math.round(widget.availableWidth * 0.34)
                    : widget.availableWidth - stripNumber.width - parent.spacing
                spacing: 0

                UI.Label {
                    width: parent.width
                    size: 13
                    font.weight: UI.Style.weightMedium
                    text: EdgeLocale.dayName(widget.now.getDay(), Locale.LongFormat)
                }
                UI.Label {
                    width: parent.width
                    size: widget.subSize
                    color: UI.Style.inkMuted
                    text: widget.countText
                }
            }
        }

        Column {
            visible: widget.count > 0
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - stripDate.width - parent.spacing
            spacing: widget.spacing + 2

            Repeater {
                model: widget.strip ? widget.shown : []
                delegate: eventLine
            }
        }
    }

    Component {
        id: eventLine

        Item {
            id: line
            required property var modelData
            width: parent ? parent.width : 0
            // The model sets these rows at 1.5 line height.
            height: Math.max(when.implicitHeight, name.implicitHeight, Math.round(UI.Style.px(12.5) * 1.5))

            Rectangle {
                width: 3
                height: parent.height
                radius: 2
                // The event's calendar's colour, as Calendar shows it.
                color: line.modelData.colour.length > 0 ? line.modelData.colour : UI.Style.accent
            }

            UI.Label {
                id: when
                x: 11
                anchors.baseline: name.baseline
                size: 12.5
                color: UI.Style.inkMuted
                font.features: { "tnum": 1 }
                text: line.modelData.allDay ? qsTr("All day") : Qt.locale(UI.RegionFormat.time).toString(line.modelData.start, UI.TimeFormat.shortFormat)
            }

            UI.Label {
                id: name
                anchors.left: when.right
                anchors.leftMargin: 8
                anchors.right: parent.right
                size: 12.5
                text: line.modelData.title.length > 0 ? line.modelData.title : qsTr("Untitled event")
            }

            MouseArea {
                anchors.fill: parent
                enabled: !widget.editing
                cursorShape: Qt.PointingHandCursor
                onClicked: events.open(line.modelData.key)
            }
        }
    }
}
