pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI
import org.wildos.edgewidgets

// The time and date in the model's large light numbers, and up to two
// other cities the person picks (none until they do). The strip leaves the
// cities out, as the model does. The cities are picked from the time zone
// list Settings > Time and language > Date and time uses.
EdgeWidget {
    id: widget

    title: qsTr("Clock")
    iconName: "clock"
    stripWidth: 150
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property date now: new Date()
    property var cities: []

    readonly property bool twelveHour: /a/i.test(UI.TimeFormat.shortFormat.replace(/'[^']*'/g, ""))
    readonly property string marker: twelveHour ? (now.getHours() < 12 ? Qt.locale(UI.RegionFormat.time).amText : Qt.locale(UI.RegionFormat.time).pmText) : ""

    // The regional long date without its year: "Tuesday 30 November",
    // "Tuesday, November 30", "Dienstag, 30. November".
    readonly property string dateFormat: Qt.locale(UI.RegionFormat.time).dateFormat(Locale.LongFormat)
        .replace(/[\s,.\/-]*y+[\s,.年년]*/g, " ").trim().replace(/[,.]$/, "")

    AppsConfig {
        id: config
        widgetId: "clock"
        onChanged: widget.cities = config.list("Cities").slice(0, 2)
    }

    Component.onCompleted: cities = config.list("Cities").slice(0, 2)

    // Ticks on the minute. The time is information, not decoration, so it
    // keeps going whatever `animate` says; coming back into view catches up
    // at once in case the PC slept.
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

    HoverHandler {
        id: hover
        enabled: !widget.editing
    }

    Column {
        id: column
        width: parent.width
        spacing: widget.spacing

        Row {
            spacing: 6

            UI.Label {
                id: timeLabel
                size: widget.strip ? 30 : 36
                font.weight: UI.Style.weightLight
                font.features: { "tnum": 1 }
                lineHeight: 1.08
                text: UI.TimeFormat.withoutMarker(widget.now)
            }

            UI.Label {
                visible: widget.marker.length > 0
                anchors.baseline: timeLabel.baseline
                size: 13
                color: UI.Style.inkMuted
                text: widget.marker
            }
        }

        UI.Label {
            width: parent.width
            size: widget.subSize
            color: UI.Style.inkMuted
            text: EdgeLocale.date(widget.now, widget.dateFormat)
        }

        Row {
            visible: !widget.strip && widget.cities.length > 0
            spacing: 12

            Repeater {
                model: widget.cities

                Row {
                    id: city
                    required property string modelData
                    spacing: 4

                    UI.Label {
                        size: 12
                        color: UI.Style.inkMuted
                        text: WorldClock.city(city.modelData)
                    }

                    UI.Label {
                        size: 12
                        font.weight: UI.Style.weightMedium
                        font.features: { "tnum": 1 }
                        text: {
                            widget.now;
                            const time = WorldClock.timeIn(city.modelData, UI.TimeFormat.shortFormat);
                            const day = WorldClock.dayOffset(city.modelData);
                            // A day ahead or behind, said the short way
                            // world clocks say it.
                            return day > 0 ? qsTr("%1 +1").arg(time) : day < 0 ? qsTr("%1 -1").arg(time) : time;
                        }
                    }
                }
            }
        }
    }

    UI.IconButton {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: -7
        anchors.topMargin: -5
        width: 26
        height: 26
        visible: !widget.strip && !widget.editing && (hover.hovered || activeFocus || pickerLoader.active)
        iconName: "cog"
        iconSize: 14
        tip: qsTr("Choose other cities")
        onClicked: widget.openPicker()
    }

    function openPicker(): void {
        pickerLoader.active = true;
        pickerLoader.item.show();
        pickerLoader.item.raise();
        pickerLoader.item.requestActivate();
    }

    Loader {
        id: pickerLoader
        active: false
        sourceComponent: ClockCityPicker {
            chosen: widget.cities
            onPicked: list => config.setList("Cities", list)
            onClosing: Qt.callLater(() => pickerLoader.active = false)
        }
    }
}
