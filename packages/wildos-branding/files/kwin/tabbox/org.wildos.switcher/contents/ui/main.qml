pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Templates as T
import org.kde.kwin as KWin
import org.kde.plasma.core as PlasmaCore
import WildOS.UI as UI

// Loomra OS window switcher (Alt+Tab). Visual spec: AltTab.dc.html.
//
// The panel is a Plasma dialog rather than a plain window because only the
// dialog asks KWin to blur behind it, and the Loomra OS desktop theme already
// draws dialogs as the design's glass (35,37,41 at 0.96, 22px corners,
// 1px edge at 0.12). The theme frame contributes 14px of the design's 20px
// padding; the remaining 6px is added here.
KWin.TabBoxSwitcher {
    id: tabBox

    readonly property int itemWidth: 230
    readonly property int itemHeight: 202
    readonly property int gap: 10
    readonly property int framePadding: 6

    // The card panel, for the arrow keys. KWin hands the switcher's keys to
    // the first window it finds, which is the dimming window whenever the
    // desktop has effects, so both windows pass them here.
    property Item panel: null

    function keyPressed(event): void {
        const n = panel ? panel.count : 0;
        if (n === 0) {
            return;
        }
        let next = tabBox.currentIndex;
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Backtab) {
            next = (next - 1 + n) % n;
        } else if (event.key === Qt.Key_Right) {
            next = (next + 1) % n;
        } else if (event.key === Qt.Key_Up) {
            next = next - panel.columns >= 0 ? next - panel.columns : next;
        } else if (event.key === Qt.Key_Down) {
            next = next + panel.columns < n ? next + panel.columns : next;
        } else if (event.key === Qt.Key_Delete) {
            // Closes the selected window, as the close button on its card
            // does.
            if (panel.canCloseCurrent()) {
                tabBox.model.close(tabBox.currentIndex);
            }
            event.accepted = true;
            return;
        } else {
            return;
        }
        tabBox.currentIndex = next;
        event.accepted = true;
    }

    // The design dims the desktop by 30% while switching. Without a
    // compositor a translucent window would paint solid, so it is skipped.
    // Created before the panel so the panel maps above it.
    Instantiator {
        active: tabBox.visible && tabBox.compositing

        delegate: Window {
            id: dim

            // Rises from clear with the panel's fade.
            property real strength: 0

            flags: Qt.Popup | Qt.X11BypassWindowManagerHint | Qt.FramelessWindowHint
                   | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
            color: Qt.rgba(UI.Style.scrim.r, UI.Style.scrim.g, UI.Style.scrim.b, (UI.Style.dark ? 0.30 : 0.18) * strength)
            x: tabBox.screenGeometry.x
            y: tabBox.screenGeometry.y
            width: tabBox.screenGeometry.width
            height: tabBox.screenGeometry.height
            visible: true

            Item {
                anchors.fill: parent
                focus: true
                Keys.onPressed: event => tabBox.keyPressed(event)
            }

            NumberAnimation on strength {
                from: 0
                to: 1
                duration: UI.Style.motionFast
                easing: UI.Style.easeOut
            }
        }
    }

    Instantiator {
        active: tabBox.visible

        delegate: PlasmaCore.Dialog {
            id: dialog

            location: PlasmaCore.Types.Floating
            visible: true
            flags: Qt.Popup | Qt.X11BypassWindowManagerHint
            onVisibleChanged: if (visible) raise()

            // A short fade as it opens, as Windows' switcher does, instead
            // of appearing in one step. The window's content fades rather
            // than the window: KWin's own windows take no window opacity
            // from their platform plugin.
            readonly property NumberAnimation fadeIn: NumberAnimation {
                running: true
                target: dialog.contentItem
                property: "opacity"
                from: 0
                to: 1
                duration: UI.Style.motionFast
                easing: UI.Style.easeOut
            }
            x: tabBox.screenGeometry.x + Math.round((tabBox.screenGeometry.width - width) / 2)
            y: tabBox.screenGeometry.y + Math.round((tabBox.screenGeometry.height - height) / 2)

            mainItem: FocusScope {
                id: panel

                focus: true

                readonly property int count: grid.count

                function canCloseCurrent(): bool {
                    const card = repeater.itemAt(tabBox.currentIndex);
                    return card !== null && card.canClose;
                }

                // As many columns as fit across 90% of the screen, then balanced
                // so a second row is never a single straggler.
                readonly property int maxColumns: Math.max(1, Math.floor((tabBox.screenGeometry.width * 0.9 - 40 + tabBox.gap) / (tabBox.itemWidth + tabBox.gap)))
                readonly property int rows: Math.max(1, Math.ceil(count / maxColumns))
                readonly property int columns: Math.max(1, Math.ceil(count / rows))
                readonly property int maxVisibleRows: Math.max(1, Math.floor((tabBox.screenGeometry.height * 0.8 - 70 + tabBox.gap) / (tabBox.itemHeight + tabBox.gap)))

                width: Math.max(columns * (tabBox.itemWidth + tabBox.gap) - tabBox.gap, 300) + tabBox.framePadding * 2
                height: scroller.height + 14 + hint.height + tabBox.framePadding * 2

                Accessible.role: Accessible.List
                Accessible.name: qsTr("Switch windows")

                Keys.onPressed: event => tabBox.keyPressed(event)
                Component.onCompleted: tabBox.panel = panel
                Component.onDestruction: if (tabBox.panel === panel) tabBox.panel = null

                Flickable {
                    id: scroller

                    x: tabBox.framePadding
                    y: tabBox.framePadding
                    width: parent.width - tabBox.framePadding * 2
                    height: panel.count === 0
                            ? 120
                            : Math.min(panel.rows, panel.maxVisibleRows) * (tabBox.itemHeight + tabBox.gap) - tabBox.gap
                    contentWidth: width
                    contentHeight: grid.height
                    interactive: contentHeight > height
                    clip: interactive
                    boundsBehavior: Flickable.StopAtBounds
                    T.ScrollBar.vertical: UI.ScrollBar {
                        // Sits in the panel's padding, clear of the cards.
                        parent: panel
                        x: panel.width - width
                        y: scroller.y
                        height: scroller.height
                    }

                    // Keeps the selection in view when there are more rows than fit,
                    // and the scroll inside the list's real bounds: the
                    // switcher opens at a placeholder height before the windows
                    // are counted, and a scroll made to fit that left every
                    // card's top cut off once the list grew.
                    readonly property real selectedTop: Math.floor(tabBox.currentIndex / panel.columns) * (tabBox.itemHeight + tabBox.gap)
                    function keepSelectionInView() {
                        let y = contentY;
                        if (selectedTop < y) {
                            y = selectedTop;
                        } else if (selectedTop + tabBox.itemHeight > y + height) {
                            y = selectedTop + tabBox.itemHeight - height;
                        }
                        contentY = Math.max(0, Math.min(y, contentHeight - height));
                    }
                    onSelectedTopChanged: keepSelectionInView()
                    onHeightChanged: keepSelectionInView()
                    onContentHeightChanged: keepSelectionInView()

                    // The selection ring and fill, shared by every card so
                    // it glides from one to the next instead of jumping.
                    Rectangle {
                        id: highlight

                        readonly property Item card: repeater.count > 0 ? repeater.itemAt(tabBox.currentIndex) : null
                        property bool settled: false

                        x: grid.x + (card ? card.x : 0)
                        y: grid.y + (card ? card.y : 0)
                        width: tabBox.itemWidth
                        height: tabBox.itemHeight
                        visible: card !== null
                        radius: UI.Style.radiusLg
                        color: UI.Style.accentSoft
                        border.width: 2
                        border.color: UI.Style.accent

                        // Opening puts it straight on the first card.
                        onCardChanged: if (card && !settled) Qt.callLater(() => highlight.settled = true)

                        Behavior on x { enabled: highlight.settled; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
                        Behavior on y { enabled: highlight.settled; NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut } }
                    }

                    Grid {
                        id: grid

                        readonly property int count: repeater.count

                        anchors.horizontalCenter: parent.horizontalCenter
                        columns: panel.columns
                        spacing: tabBox.gap

                        Repeater {
                            id: repeater

                            model: tabBox.model

                            delegate: SwitcherItem {
                                required property int index
                                required property string caption
                                required property var icon
                                required property var windowId
                                required property bool closeable

                                width: tabBox.itemWidth
                                height: tabBox.itemHeight
                                title: caption
                                iconSource: icon
                                windowUuid: windowId
                                canClose: closeable && typeof tabBox.model.close !== "undefined"
                                selected: index === tabBox.currentIndex

                                onActivated: tabBox.model.activate(index)
                                onCloseRequested: tabBox.model.close(index)
                            }
                        }
                    }
                }

                UI.Label {
                    anchors.centerIn: scroller
                    visible: panel.count === 0
                    text: qsTr("No open windows")
                    size: 14
                    font.weight: UI.Style.weightMedium
                }

                UI.Label {
                    id: hint

                    x: tabBox.framePadding
                    y: scroller.y + scroller.height + 14
                    width: parent.width - tabBox.framePadding * 2
                    horizontalAlignment: Text.AlignHCenter
                    // When the switcher was opened without holding a modifier
                    // there is nothing to release, so Enter confirms instead.
                    text: tabBox.noModifierGrab
                          ? qsTr("Use the arrow keys to move along. Press Enter to switch.")
                          : qsTr("Hold Alt and press Tab to move along, Shift+Tab or the arrow keys to go back. Release to switch.")
                    color: UI.Style.inkMuted
                    size: 12
                }
            }
        }
    }
}
