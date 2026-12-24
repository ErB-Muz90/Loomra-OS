pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.calendarevents
import "Formats.js" as Formats

// The chosen day's events under the calendar, from the calendars in Calendar
// (Loomra OS Mail), as the Windows clock showed the Calendar app's agenda. A
// few fit; the rest are a click away in Calendar. Loaded by CalendarCard only
// while the flyout is open, from a file of its own so the flyout still
// opens if the events reader (wildos-edgewidgets) is missing.
Column {
    id: agenda

    property date day: new Date()
    // The month grid's days, to dot those with events (CalendarCard).
    property date markFrom: new Date()
    property int markDays: 0
    readonly property var marks: events.marks
    readonly property int most: 3
    readonly property int count: events.events.length
    readonly property var shown: events.events.slice(0, most)
    // The names line up after the widest time this clock writes.
    readonly property real whenWidth: Math.ceil(Math.max(allDayWidth.advanceWidth, timeWidth.advanceWidth))

    // The buttons the keyboard moves through, in order.
    function stops(): var {
        const list = [];
        for (let i = 0; i < rows.count; i++) {
            list.push(rows.itemAt(i));
        }
        if (more.visible) {
            list.push(more);
        }
        return list;
    }

    spacing: 2

    TextMetrics {
        id: allDayWidth
        font.family: UI.Style.fontFamily
        font.pixelSize: UI.Style.px(12)
        text: qsTr("All day")
    }
    TextMetrics {
        id: timeWidth
        font.family: UI.Style.fontFamily
        font.pixelSize: UI.Style.px(12)
        text: Formats.time(new Date(2000, 0, 1, 22, 58))
    }

    TodayEvents {
        id: events
        onlyIfUsed: true
        day: agenda.day
        markFrom: agenda.markFrom
        markDays: agenda.markDays
    }

    Repeater {
        id: rows
        model: agenda.shown

        CardButton {
            id: row
            required property var modelData
            width: agenda.width
            height: 32
            radius: 6
            accessibleName: (row.modelData.allDay ? qsTr("All day") : Formats.time(row.modelData.start))
                + ", " + (row.modelData.title.length > 0 ? row.modelData.title : qsTr("Untitled event"))
            onClicked: events.open(row.modelData.key)

            Rectangle {
                x: 6
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 18
                radius: 2
                color: row.modelData.colour.length > 0 ? row.modelData.colour : UI.Style.accent
            }

            UI.Label {
                id: when
                x: 17
                width: agenda.whenWidth
                anchors.verticalCenter: parent.verticalCenter
                size: 12
                color: UI.Style.inkMuted
                font.features: { "tnum": 1 }
                text: row.modelData.allDay ? qsTr("All day") : Formats.time(row.modelData.start)
            }

            UI.Label {
                anchors.left: when.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                size: 12
                elide: Text.ElideRight
                text: row.modelData.title.length > 0 ? row.modelData.title : qsTr("Untitled event")
            }
        }
    }

    CardButton {
        id: more
        visible: agenda.count > agenda.most
        width: moreLabel.implicitWidth + 12
        height: 28
        radius: 6
        accessibleName: moreLabel.text
        onClicked: events.open()

        UI.Label {
            id: moreLabel
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            size: 12
            color: UI.Style.accentText
            font.underline: more.hovered
            text: agenda.count - agenda.most === 1 ? qsTr("1 more in Calendar") : qsTr("%1 more in Calendar").arg(agenda.count - agenda.most)
        }
    }
}
