pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI
import "clicks.js" as Clicks

// The top of Home, as in File Explorer: Quick access, the folders pinned
// (with a pin) and the ones opened most, as large tiles. A double click or
// Enter opens one; its menu pins and unpins it.
Column {
    id: quick

    required property var view
    readonly property int across: Math.max(2, Math.floor((width + 10) / 230))
    property bool folded: false

    spacing: 10

    component Heading: T.AbstractButton {
        id: heading

        property bool open: true

        width: row.implicitWidth + 16
        height: Math.max(30, row.implicitHeight + 8)
        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        Accessible.role: Accessible.Button
        Accessible.name: text

        background: Rectangle {
            radius: UI.Style.radiusXs
            color: heading.hovered ? UI.Style.surfaceHover : "transparent"
        }

        contentItem: Row {
            id: row
            x: 4
            spacing: 6
            UI.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: heading.open ? "chevron-down" : "chevron-right"
                size: 12
                strokeWidth: 2.2
                color: UI.Style.inkMuted
            }
            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                text: heading.text
                font.weight: UI.Style.weightSemiBold
                color: UI.Style.inkStatus
            }
        }
    }

    Heading {
        text: qsTr("Quick access")
        open: !quick.folded
        Accessible.role: Accessible.Heading
        onClicked: quick.folded = !quick.folded
    }

    Grid {
        id: grid
        visible: !quick.folded
        width: parent.width
        columns: quick.across
        columnSpacing: 10
        rowSpacing: 10

        Repeater {
            model: Home.quickAccess

            delegate: T.AbstractButton {
                id: tile

                required property var modelData
                readonly property url url: modelData.url

                width: (grid.width - (quick.across - 1) * grid.columnSpacing) / quick.across
                height: Math.max(64, texts.implicitHeight + 24)
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.Button
                Accessible.name: modelData.name
                Accessible.description: modelData.subtitle
                onClicked: {
                    if (Settings.singleClick && !Clicks.tooSoon(Qt.styleHints.mouseDoubleClickInterval)) {
                        Clicks.opened();
                        quick.view.folder.openUrl(url);
                    }
                }
                onDoubleClicked: {
                    if (!Settings.singleClick) {
                        quick.view.folder.openUrl(url);
                    }
                }
                HoverHandler {
                    enabled: Settings.singleClick
                    cursorShape: Qt.PointingHandCursor
                }
                Keys.onReturnPressed: quick.view.folder.openUrl(url)
                Keys.onEnterPressed: quick.view.folder.openUrl(url)

                background: Rectangle {
                    radius: UI.Style.radiusMd
                    // Fades in on hover and clears at once, so moving along a list
                    // never lights two items. It comes before the colour so it sees
                    // the change in hover first.
                    Behavior on color {
                        enabled: tile.hovered || drop.containsDrag
                        ColorAnimation { duration: UI.Style.hoverDuration }
                    }
                    color: tile.down ? UI.Style.surfacePressed : tile.hovered || drop.containsDrag ? UI.Style.surfaceHover : UI.Style.surfaceRest

                    UI.FocusRing {
                        visible: tile.visualFocus
                        targetRadius: UI.Style.radiusMd
                    }
                }

                contentItem: Item {
                    FileIcon {
                        id: icon
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        size: 40
                        iconName: tile.modelData.iconName
                    }

                    Column {
                        id: texts
                        anchors.left: icon.right
                        anchors.leftMargin: 12
                        anchors.right: pin.visible ? pin.left : parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        UI.Label {
                            width: parent.width
                            text: tile.modelData.name
                        }
                        UI.Label {
                            width: parent.width
                            visible: text.length > 0
                            text: tile.modelData.subtitle
                            size: 12
                            color: UI.Style.inkMuted
                        }
                    }

                    UI.Icon {
                        id: pin
                        visible: tile.modelData.pinned
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        name: "pin"
                        size: 14
                        strokeWidth: 1.8
                        color: UI.Style.inkMuted
                    }
                }

                TapHandler {
                    acceptedButtons: Qt.RightButton | Qt.MiddleButton
                    onTapped: (point, button) => {
                        if (button === Qt.MiddleButton) {
                            quick.view.newTab(tile.url, false);
                        } else {
                            quick.view.openQuickAccessMenu(tile, point.position.x, point.position.y, tile.modelData);
                        }
                    }
                }

                DropArea {
                    id: drop
                    anchors.fill: parent
                    onEntered: drag => drag.accept(drag.proposedAction)
                    onDropped: dropEvent => quick.view.dropUrls(dropEvent, tile.url)
                }
            }
        }
    }

    UI.Label {
        // Room under the tiles before the files.
        topPadding: 6
        width: parent.width
        visible: !!quick.view.folder && quick.view.folder.count === 0 && Home.loaded && quick.view.folder.searchText.length === 0
        wrapMode: Text.Wrap
        text: Home.showRecent ? qsTr("Files you open will show here, and files you add to Favourites from their menu.")
                              : qsTr("Files you add to Favourites from their menu will show here.")
        color: UI.Style.inkMuted
    }
}
