pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI

// The places column from FilesDetails.dc.html: the Home folders, then
// This computer and the drives, then the Recycle Bin. Each opens to its
// folders underneath, as File Explorer's navigation pane does.
Item {
    id: sidebar

    required property var folder
    required property var view
    readonly property int currentRow: folder && tree.revision >= 0 ? tree.rowFor(folder.url) : -1
    readonly property bool focused: list.activeFocus
    // The width while its edge is being dragged; 0 otherwise.
    property int dragWidth: 0
    // Narrow windows keep room for the files whatever width was chosen.
    readonly property int widest: parent ? Math.max(140, Math.min(420, parent.width - 360)) : 420

    width: dragWidth > 0 ? dragWidth : Math.min(Settings.sidebarWidth, widest)

    // Rearranging the pins, as Quick access in File Explorer: the line
    // shows the gap a pin or a dropped folder lands in, counted from above
    // the first pin; -1 when there is none.
    property int insertGap: -1
    // The pin being dragged up or down the sidebar, or -1.
    property int movingPin: -1
    property point movingAt
    readonly property int firstPin: PlacesModel.revision >= 0 ? PlacesModel.firstPinRow() : -1
    readonly property int pinCount: PlacesModel.revision >= 0 ? PlacesModel.pinCount() : 0

    FolderTree {
        id: tree
        onRevealed: row => {
            if (row >= 0) {
                list.positionViewAtIndex(row, ListView.Contain);
            }
        }
    }

    // Expand to open folder: the tree follows the folder that is open.
    function follow() {
        if (NavigationPane.expandToOpen && folder) {
            tree.reveal(folder.url);
        }
    }

    onFolderChanged: follow()

    Connections {
        target: sidebar.folder
        function onUrlChanged() {
            sidebar.follow();
        }
        function onSortChanged() {
            tree.resort(sidebar.folder.url);
        }
    }

    Connections {
        target: NavigationPane
        function onChanged() {
            sidebar.follow();
        }
    }

    function toggleRow(row) {
        tree.toggle(row);
    }

    function takeFocus() {
        view.keyboardUsed = true;
        list.forceActiveFocus(Qt.TabFocusReason);
    }

    // The next place up or down from a row, stepping over the dividers.
    function stepFrom(row, by) {
        for (let i = row + by; i >= 0 && i < list.count; i += by) {
            if (tree.get(i).kind !== "separator") {
                return i;
            }
        }
        return row;
    }

    function handleKey(event) {
        const row = list.currentIndex;
        switch (event.key) {
        case Qt.Key_Up:
            list.currentIndex = stepFrom(row, -1);
            break;
        case Qt.Key_Down:
            list.currentIndex = stepFrom(row, 1);
            break;
        case Qt.Key_Right:
            // Opens a folder, then steps into it, as in File Explorer.
            if (row >= 0) {
                const place = tree.get(row);
                if (place.expanded) {
                    list.currentIndex = stepFrom(row, 1);
                } else if (place.expandable) {
                    tree.expand(row);
                }
            }
            break;
        case Qt.Key_Left:
            if (row >= 0) {
                if (tree.get(row).expanded) {
                    tree.collapse(row);
                } else if (tree.parentRow(row) >= 0) {
                    list.currentIndex = tree.parentRow(row);
                }
            }
            break;
        case Qt.Key_Home:
            list.currentIndex = stepFrom(-1, 1);
            break;
        case Qt.Key_End:
            list.currentIndex = stepFrom(list.count, -1);
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space:
            if (row >= 0) {
                open(tree.get(row), (event.modifiers & Qt.ControlModifier) !== 0);
            }
            break;
        case Qt.Key_Menu:
            openMenuAt(row);
            break;
        case Qt.Key_F10:
            if (!(event.modifiers & Qt.ShiftModifier)) {
                return;
            }
            openMenuAt(row);
            break;
        case Qt.Key_Escape:
            view.focusContent();
            break;
        default:
            return;
        }
        event.accepted = true;
    }

    // The gap a folder dropped at y on a row would be pinned in, or -1 to
    // drop it into the place as before. Only a row's top and bottom edges
    // are gaps, so the middle of a pin still takes files, as on Windows.
    // Rows count as places here; folders opened under one are never gaps.
    function dropGap(treeRow, y, h, urls) {
        const edge = Math.max(6, Math.round(h / 4));
        const row = tree.placeAt(treeRow);
        if (row < 0) {
            return treeRow === tree.rowForPlace(firstPin) - 1 && y >= h - edge && PlacesModel.canPinAll(urls) ? 0 : -1;
        }
        let gap = -1;
        if (row >= firstPin && row < firstPin + pinCount) {
            if (y < edge) {
                gap = row - firstPin;
            } else if (y >= h - edge) {
                gap = row - firstPin + 1;
            }
        } else if (treeRow === tree.rowForPlace(firstPin) - 1 && y >= h - edge) {
            gap = 0;
        } else if (row === firstPin + pinCount) {
            // The divider under the pins.
            gap = pinCount;
        }
        return gap >= 0 && PlacesModel.canPinAll(urls) ? gap : -1;
    }

    // The gap nearest a point while a pin is dragged, in the list's own
    // coordinates; anywhere above the pins is the top, below them the end.
    function reorderGap(y) {
        for (let i = 0; i < pinCount; ++i) {
            const item = list.itemAtIndex(tree.rowForPlace(firstPin + i));
            if (item && y < item.y + item.height / 2) {
                return i;
            }
        }
        return pinCount;
    }

    function trackPin(scenePoint) {
        const inSidebar = sidebar.mapFromItem(null, scenePoint.x, scenePoint.y);
        movingAt = inSidebar;
        // Taken out sideways, the drag is called off.
        if (inSidebar.x < -24 || inSidebar.x > width + 24) {
            insertGap = -1;
            return;
        }
        insertGap = reorderGap(list.contentItem.mapFromItem(null, scenePoint.x, scenePoint.y).y);
        // Near the top or bottom the list scrolls on its own.
        const y = inSidebar.y - list.y;
        scroller.step = y < 24 ? -8 : y > list.height - 24 ? 8 : 0;
    }

    function dropPin() {
        const from = movingPin;
        const gap = insertGap;
        movingPin = -1;
        insertGap = -1;
        scroller.step = 0;
        if (from >= 0 && gap >= 0) {
            PlacesModel.movePin(from, gap > from ? gap - 1 : gap);
        }
    }

    function openMenuAt(row) {
        const item = list.itemAtIndex(row);
        if (item) {
            view.keyboardUsed = true;
            view.openPlaceMenu(item, 24, item.height / 2, tree.get(row));
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Metrics.sidebar
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: UI.Style.divider
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        anchors.leftMargin: 8
        anchors.rightMargin: 9
        spacing: 1
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: tree
        ScrollBar.vertical: UI.ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Places")
        // Tab and F6 bring the keyboard here; it starts on the place that
        // is open. The arrow keys are handled above so they step over the
        // dividers.
        activeFocusOnTab: true
        keyNavigationEnabled: false
        currentIndex: -1
        onActiveFocusChanged: {
            if (activeFocus) {
                currentIndex = sidebar.currentRow >= 0 ? sidebar.currentRow : sidebar.stepFrom(-1, 1);
            }
        }
        Keys.onPressed: event => sidebar.handleKey(event)

        Timer {
            id: scroller
            property int step: 0
            interval: 16
            repeat: true
            running: step !== 0 && sidebar.movingPin >= 0
            onTriggered: list.contentY = Math.max(list.originY, Math.min(list.contentY + step, list.originY + list.contentHeight - list.height))
        }

        // In the list's content, so it scrolls with the places.
        Rectangle {
            id: insertLine
            readonly property Item below: sidebar.insertGap >= 0 && tree.revision >= 0 ? list.itemAtIndex(tree.rowForPlace(sidebar.firstPin + sidebar.insertGap)) : null
            visible: below !== null
            z: 10
            x: 4
            y: below ? Math.round(below.y - list.spacing / 2 - height / 2) : 0
            width: list.width - 8
            height: 2
            radius: 1
            color: UI.Style.accent
        }

        delegate: Item {
            id: place

            required property string name
            required property string iconName
            required property url url
            required property string kind
            required property string udi
            required property bool removable
            required property int depth
            required property bool expandable
            required property bool expanded
            required property int placeRow
            required property int index
            readonly property bool current: index === sidebar.currentRow
            readonly property bool focusMarked: list.activeFocus && index === list.currentIndex
            readonly property bool moving: kind === "pinned" && sidebar.movingPin === placeRow - sidebar.firstPin

            width: ListView.view.width
            height: kind === "separator" ? 17 : Metrics.placeHeight
            opacity: moving ? 0.45 : 1

            DropArea {
                id: placeDrop
                // The gap a drop here pins in, or -1 to drop into the place.
                property int gap: -1
                readonly property bool into: containsDrag && gap < 0
                readonly property bool takesFiles: place.kind !== "separator" && place.kind !== "computer" && place.kind !== "home" && place.kind !== "gallery" && place.url.toString().length > 0
                anchors.fill: parent
                enabled: place.kind !== "separator" || place.placeRow === sidebar.firstPin + sidebar.pinCount

                function track(drag) {
                    gap = sidebar.dropGap(place.index, drag.y, place.height, drag.urls);
                    sidebar.insertGap = gap;
                    if (gap >= 0) {
                        drag.accept(Qt.LinkAction);
                    } else if (takesFiles) {
                        drag.accept(drag.proposedAction);
                    } else {
                        drag.accepted = false;
                    }
                }

                onEntered: drag => track(drag)
                onPositionChanged: drag => track(drag)
                onExited: {
                    if (gap >= 0 && sidebar.insertGap === gap) {
                        sidebar.insertGap = -1;
                    }
                    gap = -1;
                }
                onDropped: drop => {
                    const at = gap;
                    gap = -1;
                    sidebar.insertGap = -1;
                    if (at >= 0) {
                        drop.accept(Qt.LinkAction);
                        PlacesModel.pinAt(drop.urls, at);
                    } else if (takesFiles) {
                        sidebar.view.dropUrls(drop, place.url);
                    }
                }
            }

            Rectangle {
                visible: place.kind === "separator"
                x: 10
                width: parent.width - 20
                height: 1
                anchors.verticalCenter: parent.verticalCenter
                color: Metrics.rule
            }

            T.AbstractButton {
                id: button
                visible: place.kind !== "separator"
                anchors.fill: parent
                hoverEnabled: true
                focusPolicy: Qt.NoFocus
                Accessible.role: Accessible.Button
                Accessible.name: place.name
                Accessible.focused: place.focusMarked
                Accessible.description: place.expandable ? (place.expanded ? qsTr("Expanded") : qsTr("Collapsed")) : ""
                onClicked: sidebar.open(place, false)

                background: Rectangle {
                    radius: UI.Style.radiusXs
                    // Fades in on hover and clears at once, so moving along
                    // the list never lights two places, and the light theme's
                    // white hover never fades through grey. It comes before
                    // the colour so it sees the change in hover first.
                    Behavior on color {
                        enabled: button.hovered || eject.hovered || placeDrop.into
                        ColorAnimation { duration: UI.Style.hoverDuration }
                    }
                    color: button.down ? UI.Style.surfacePressed
                         : (button.hovered || eject.hovered) && sidebar.movingPin < 0 || placeDrop.into ? UI.Style.surfaceHover
                         : place.current ? UI.Style.surfaceSelected : UI.Style.surfaceHoverClear

                    // On the row's own edge: the list clips at its sides.
                    UI.FocusRing {
                        visible: place.focusMarked
                        anchors.margins: 0
                        targetRadius: UI.Style.radiusXs - 4
                    }
                }

                TapHandler {
                    acceptedButtons: Qt.MiddleButton | Qt.RightButton
                    onTapped: (point, pressed) => {
                        if (pressed === Qt.MiddleButton) {
                            sidebar.open(place, true);
                        } else {
                            sidebar.view.openPlaceMenu(button, point.position.x, point.position.y, place);
                        }
                    }
                }

                // Opens the folders underneath without opening the place.
                MouseArea {
                    id: chevron
                    x: 2 + place.depth * 14
                    width: 18
                    height: parent.height
                    visible: place.expandable
                    hoverEnabled: true
                    onClicked: tree.toggle(place.index)

                    UI.Icon {
                        anchors.centerIn: parent
                        name: place.expanded ? "chevron-down" : "chevron-right"
                        size: 10
                        strokeWidth: 2.2
                        color: chevron.containsMouse ? UI.Style.ink : UI.Style.inkMuted
                    }
                }

                UI.Icon {
                    id: icon
                    x: 20 + place.depth * 14
                    anchors.verticalCenter: parent.verticalCenter
                    name: place.iconName
                    size: 16
                    strokeWidth: 1.8
                    color: place.current ? UI.Style.accent : UI.Style.ink
                }

                UI.Label {
                    anchors.left: icon.right
                    anchors.leftMargin: 10
                    anchors.right: eject.visible ? eject.left : parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    text: place.name
                    font.weight: place.current ? UI.Style.weightMedium : UI.Style.weightRegular
                }

                UI.IconButton {
                    id: eject
                    visible: place.removable && place.url.toString().length > 0 && (button.hovered || hovered)
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24
                    radius: UI.Style.radiusXs
                    iconName: "eject"
                    iconSize: 13
                    tip: qsTr("Eject %1").arg(place.name)
                    focusPolicy: Qt.NoFocus
                    onClicked: FileOps.ejectDrive(place.udi)
                }

                // A pin is dragged up or down within the sidebar only, so
                // dropping it anywhere else never moves the folder itself.
                DragHandler {
                    id: reorder
                    enabled: place.kind === "pinned"
                    target: null
                    // A finger on a touch screen scrolls the places.
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                    grabPermissions: PointerHandler.CanTakeOverFromAnything
                    onActiveChanged: {
                        if (active) {
                            sidebar.movingPin = place.placeRow - sidebar.firstPin;
                            sidebar.trackPin(centroid.scenePosition);
                        } else {
                            sidebar.dropPin();
                        }
                    }
                    onCentroidChanged: {
                        if (active) {
                            sidebar.trackPin(centroid.scenePosition);
                        }
                    }
                    onCanceled: sidebar.insertGap = -1
                }
            }
        }
    }

    // What follows the pointer while a pin is dragged.
    Rectangle {
        id: ghost
        visible: sidebar.movingPin >= 0
        readonly property var pin: visible ? PlacesModel.get(sidebar.firstPin + sidebar.movingPin) : null
        x: Math.round(Math.max(4, Math.min(sidebar.width - width - 4, sidebar.movingAt.x - 24)))
        y: Math.round(sidebar.movingAt.y - height / 2)
        z: 20
        width: Math.min(sidebar.width - 8, ghostRow.implicitWidth + 24)
        height: Metrics.placeHeight
        radius: UI.Style.radiusXs
        color: UI.Style.surfaceSelected
        border.width: 1
        border.color: UI.Style.accentBorder
        opacity: 0.92

        Row {
            id: ghostRow
            x: 10
            spacing: 10
            anchors.verticalCenter: parent.verticalCenter
            UI.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: ghost.pin ? ghost.pin.iconName : ""
                size: 16
                strokeWidth: 1.8
                color: UI.Style.ink
            }
            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, sidebar.width - 60)
                text: ghost.pin ? ghost.pin.name : ""
            }
        }
    }

    // The edge between the places and the files: drag it to make the
    // places wider or narrower, double-click to put it back.
    MouseArea {
        id: grip
        anchors.right: parent.right
        anchors.rightMargin: -3
        width: 7
        height: parent.height
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        Accessible.role: Accessible.Separator
        Accessible.name: qsTr("Sidebar width")
        property real startX
        property int startWidth

        onPressed: mouse => {
            startX = mapToItem(null, mouse.x, 0).x;
            startWidth = sidebar.width;
        }
        onPositionChanged: mouse => {
            if (pressed) {
                sidebar.dragWidth = Math.max(140, Math.min(sidebar.widest, Math.round(startWidth + mapToItem(null, mouse.x, 0).x - startX)));
            }
        }
        onReleased: {
            if (sidebar.dragWidth > 0) {
                Settings.sidebarWidth = sidebar.dragWidth;
                sidebar.dragWidth = 0;
            }
        }
        onDoubleClicked: Settings.sidebarWidth = Metrics.sidebarWidth

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: grip.pressed ? 2 : 1
            height: parent.height
            color: UI.Style.accent
            opacity: grip.pressed ? 1 : grip.containsMouse ? 0.6 : 0
            Behavior on opacity {
                NumberAnimation { duration: UI.Style.hoverDuration }
            }
        }
    }

    function open(place, inNewTab) {
        if (place.kind === "drive" && place.url.toString().length === 0) {
            if (inNewTab) {
                view.newTab("wildos:computer");
            }
            view.folder.openDrive(place.udi);
            return;
        }
        if (inNewTab) {
            view.newTab(place.url);
        } else {
            folder.openUrl(place.url);
            view.focusContent();
        }
    }
}
