pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.ksvg as KSvg
import WildOS.UI as UI

// The phone flyout (Tray.dc): the phone with its battery and a way to its
// settings, the quick tiles, then the files it sent lately. Plasma's theme
// draws the glass; sizes are the board's outer edge less the theme's frame.
FocusScope {
    id: flyout

    required property var phone
    readonly property var link: phone.link

    KSvg.FrameSvgItem {
        id: frame
        imagePath: "dialogs/background"
        visible: false
    }

    readonly property real edgeLeft: frame.margins.left
    readonly property real edgeRight: frame.margins.right
    readonly property real edgeTop: frame.margins.top
    readonly property real edgeBottom: frame.margins.bottom
    readonly property real innerWidth: Metrics.flyoutWidth - 2 * (Metrics.glassBorder + Metrics.pad)
    readonly property real glassHeight: 2 * (Metrics.glassBorder + Metrics.pad) + body.implicitHeight
    readonly property real contentWidth: Metrics.flyoutWidth - edgeLeft - edgeRight
    readonly property real contentHeight: glassHeight - edgeTop - edgeBottom

    Layout.minimumWidth: contentWidth
    Layout.preferredWidth: contentWidth
    Layout.maximumWidth: contentWidth
    Layout.minimumHeight: contentHeight
    Layout.preferredHeight: contentHeight
    Layout.maximumHeight: contentHeight
    UI.NoPopupResize {}

    focus: true

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            flyout.phone.expanded = false;
            event.accepted = true;
        }
    }

    function ago(ms: real): string {
        const minutes = Math.floor((Date.now() - ms) / 60000);
        if (minutes < 1) {
            return qsTr("just now");
        }
        if (minutes < 60) {
            return minutes === 1 ? qsTr("1 min ago") : qsTr("%1 min ago").arg(minutes);
        }
        const hours = Math.floor(minutes / 60);
        if (hours < 24) {
            return hours === 1 ? qsTr("1 hr ago") : qsTr("%1 hr ago").arg(hours);
        }
        const days = Math.floor(hours / 24);
        return days === 1 ? qsTr("yesterday") : qsTr("%1 days ago").arg(days);
    }

    ColumnLayout {
        id: body
        x: Metrics.glassBorder + Metrics.pad - flyout.edgeLeft
        y: Metrics.glassBorder + Metrics.pad - flyout.edgeTop
        width: flyout.innerWidth
        spacing: Metrics.sectionGap

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            // The outline phone, as on Settings > Phone.
            Rectangle {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 34
                Layout.leftMargin: 1
                radius: 5
                color: "#0c0e12"
                border.width: 1.6
                border.color: Qt.rgba(1, 1, 1, 0.6)

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height - 4.5
                    width: 7
                    height: 1.4
                    radius: 0.7
                    color: Qt.rgba(1, 1, 1, 0.6)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                UI.Label {
                    Layout.fillWidth: true
                    text: flyout.link.name
                    size: 14
                    font.weight: UI.Style.weightSemiBold
                }

                RowLayout {
                    spacing: 5

                    // The battery, filled to its level.
                    Item {
                        visible: flyout.link.reachable && flyout.link.battery >= 0
                        implicitWidth: 20
                        implicitHeight: 10

                        Rectangle {
                            width: 18
                            height: 10
                            radius: 2.6
                            color: "transparent"
                            border.width: 1.1
                            border.color: UI.Style.inkMuted

                            Rectangle {
                                x: 1.8
                                y: 1.8
                                height: parent.height - 3.6
                                width: Math.max(1, (parent.width - 3.6) * Math.min(100, flyout.link.battery) / 100)
                                radius: 1.4
                                color: flyout.link.charging ? UI.Style.accent : UI.Style.ink
                            }
                        }

                        Rectangle {
                            x: 18.6
                            y: 3
                            width: 1.4
                            height: 4
                            radius: 0.7
                            color: UI.Style.inkMuted
                        }
                    }

                    UI.Label {
                        text: !flyout.link.reachable ? qsTr("Not connected")
                            : flyout.link.battery >= 0 ? (flyout.link.charging ? qsTr("%1%, charging").arg(flyout.link.battery) : qsTr("%1%").arg(flyout.link.battery))
                            : qsTr("Connected")
                        size: 12
                        color: UI.Style.inkMuted
                    }
                }
            }

            UI.IconButton {
                iconName: "cog"
                Accessible.name: qsTr("Phone settings")
                onClicked: flyout.phone.openSettings()
            }
        }

        // Quick tiles, four to a row as drawn. Only what works is here.
        GridLayout {
            Layout.fillWidth: true
            columns: 4
            columnSpacing: 8
            rowSpacing: 8

            Tile {
                iconName: "hotspot"
                text: qsTr("Hotspot")
                enabled: flyout.link.canHotspot
                onClicked: {
                    flyout.link.hotspot();
                    flyout.phone.expanded = false;
                }
            }

            Tile {
                iconName: "ring"
                text: qsTr("Ring")
                enabled: flyout.link.canRing
                onClicked: flyout.link.ring()
            }

            // Keeps the tiles at a quarter of the width while fewer than four.
            Repeater {
                model: 2
                delegate: Item {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 1
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            visible: flyout.link.recentFiles.length > 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 2
                Layout.bottomMargin: 6

                UI.Label {
                    Layout.fillWidth: true
                    text: qsTr("From your phone")
                    size: 14
                    font.weight: UI.Style.weightSemiBold
                }

                UI.LinkButton {
                    text: qsTr("Open in Files")
                    onClicked: flyout.phone.openDownloads()
                }
            }

            Repeater {
                model: flyout.link.recentFiles

                delegate: UI.ListRow {
                    required property var modelData

                    Layout.fillWidth: true
                    iconName: "document"
                    title: modelData.name
                    status: flyout.ago(modelData.when)
                    minHeight: 40
                    radius: 8
                    divider: false
                    interactive: true
                    onClicked: flyout.phone.openFile(modelData.path)
                }
            }
        }
    }

    component Tile: Rectangle {
        id: tile

        property string iconName
        property string text
        signal clicked

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: 68
        radius: 14
        color: tileArea.pressed ? UI.Style.surfacePressed : tileArea.containsMouse && enabled ? UI.Style.surfaceHover : UI.Style.tone(0.084)
        opacity: enabled ? 1 : 0.5

        Accessible.role: Accessible.Button
        Accessible.name: text

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 6

            UI.Icon {
                Layout.alignment: Qt.AlignHCenter
                name: tile.iconName
                size: 20
                strokeWidth: 1.8
                color: UI.Style.ink
            }

            UI.Label {
                Layout.alignment: Qt.AlignHCenter
                text: tile.text
                size: 12
            }
        }

        MouseArea {
            id: tileArea
            anchors.fill: parent
            hoverEnabled: true
            enabled: tile.enabled
            onClicked: tile.clicked()
        }
    }
}
