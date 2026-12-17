pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import WildOS.Mail
import WildOS.UI as UI

// Agenda: what is coming up, a running list grouped by day, with Join on
// events that have a meeting link. Built from the same events the other
// views draw, so switching to it is instant.
Item {
    id: agenda

    property date startDate: new Date()
    property int days: 30
    property string openKey

    signal eventClicked(string key, Item block)
    signal eventMenu(string key, Item from)
    signal dayClicked(date day)

    readonly property var groups: CalendarEngine.revision >= 0 ? CalendarEngine.agenda(startDate, days) : []

    QQC.ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        visible: agenda.groups.length > 0

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 0

            Repeater {
                model: agenda.groups
                delegate: ColumnLayout {
                    id: group
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 14
                    spacing: 2

                    UI.Label {
                        Layout.topMargin: 12
                        Layout.bottomMargin: 4
                        Layout.leftMargin: 8
                        text: group.modelData.label
                        size: 13
                        color: UI.Style.inkMuted
                    }

                    Repeater {
                        model: group.modelData.events
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            readonly property bool current: agenda.openKey === modelData.key
                            Layout.fillWidth: true
                            implicitHeight: Math.max(48, content.implicitHeight + 16)
                            radius: UI.Style.radiusXs
                            color: rowMouse.pressed ? UI.Style.surfacePressed : current ? UI.Style.surfaceSelected : rowMouse.containsMouse ? MailStyle.paneHover : MailStyle.paneHoverClear
                            border.width: rowMouse.activeFocus ? 2 : 0
                            border.color: UI.Style.accent
                            Behavior on color {
                                enabled: rowMouse.containsMouse
                                ColorAnimation { duration: UI.Style.hoverDuration }
                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                activeFocusOnTab: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                Accessible.role: Accessible.Button
                                Accessible.name: row.modelData.title + ", " + row.modelData.rangeText
                                onClicked: function (event) {
                                    if (event.button === Qt.RightButton) {
                                        agenda.eventMenu(row.modelData.key, row);
                                    } else {
                                        agenda.eventClicked(row.modelData.key, row);
                                    }
                                }
                                Keys.onReturnPressed: agenda.eventClicked(row.modelData.key, row)
                                Keys.onSpacePressed: agenda.eventClicked(row.modelData.key, row)
                                Keys.onMenuPressed: agenda.eventMenu(row.modelData.key, row)
                            }

                            RowLayout {
                                id: content
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 12

                                UI.Label {
                                    Layout.preferredWidth: 54
                                    text: row.modelData.allDay ? qsTr("All day") : row.modelData.timeText
                                    size: 13
                                    color: UI.Style.inkMuted
                                    elide: Text.ElideRight
                                }
                                Rectangle {
                                    implicitWidth: 10
                                    implicitHeight: 10
                                    radius: 3
                                    color: row.modelData.categoryColor || row.modelData.color
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    UI.Label {
                                        Layout.fillWidth: true
                                        text: row.modelData.title
                                        size: 13.5
                                        font.weight: UI.Style.weightMedium
                                        elide: Text.ElideRight
                                    }
                                    UI.Label {
                                        Layout.fillWidth: true
                                        visible: text.length > 0
                                        text: row.modelData.location || (row.modelData.meetingLink ? qsTr("Meeting link") : "")
                                        size: 12
                                        color: UI.Style.inkMuted
                                        elide: Text.ElideRight
                                    }
                                }
                                UI.Button {
                                    visible: (row.modelData.meetingLink || "").length > 0
                                    kind: "primary"
                                    size: "small"
                                    text: qsTr("Join")
                                    onClicked: Qt.openUrlExternally(row.modelData.meetingLink)
                                }
                            }
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                implicitHeight: 16
            }
        }
    }

    // Nothing coming up.
    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 340)
        visible: agenda.groups.length === 0 && CalendarEngine.ready
        spacing: 6
        MailIcon {
            Layout.alignment: Qt.AlignHCenter
            name: "calendar"
            size: 28
            color: UI.Style.iconMuted
        }
        UI.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Nothing coming up")
            size: 15
            font.weight: UI.Style.weightSemiBold
        }
        UI.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: qsTr("Events in the next %1 days show here.").arg(agenda.days)
            size: 13
            color: UI.Style.inkMuted
        }
    }
}
