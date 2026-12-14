import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasma5support as P5Support
import org.kde.kirigami as Kirigami
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The Task view button beside Start: opens KWin's Overview, which shows every
// window and the virtual desktops, as Win+Tab does. It shares Start's 46 px
// square, hover fill and press dip so the two read as one pair.
PlasmoidItem {
    id: root

    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    // Hidden from Settings > Personalisation > Taskbar. Compared with false
    // so a shell from before the switch existed still shows it.
    Plasmoid.status: WildOS.TaskbarStyle.taskView === false ? PlasmaCore.Types.HiddenStatus : PlasmaCore.Types.ActiveStatus
    Plasmoid.icon: UI.Style.dark ? "wildos-task-view" : "wildos-task-view-light"
    preferredRepresentation: fullRepresentation
    toolTipMainText: qsTr("Task view")
    toolTipSubText: "Win+Tab"

    // The taskbar's size: 1 at Standard, everything here in proportion.
    readonly property real s: WildOS.TaskbarStyle.scale

    Layout.minimumWidth: Math.round(46 * s)
    Layout.maximumWidth: Math.round(46 * s)

    // KWin's Overview is a global shortcut; invoking it through the shortcut
    // service toggles it exactly as the keys would.
    function toggleOverview(): void {
        runner.connectSource("dbus-send --session --type=method_call --dest=org.kde.kglobalaccel "
            + "/component/kwin org.kde.kglobalaccel.Component.invokeShortcut string:Overview");
    }

    function openSettings(): void {
        runner.connectSource("kstart --desktopfile org.wildos.settings -- wildos-settings --page multitasking");
    }

    P5Support.DataSource {
        id: runner
        engine: "executable"
        onNewData: source => disconnectSource(source)
    }

    fullRepresentation: MouseArea {
        id: button

        Layout.minimumWidth: Math.round(46 * root.s)
        Layout.preferredWidth: Math.round(46 * root.s)
        Layout.minimumHeight: Math.round(46 * root.s)
        Layout.preferredHeight: Math.round(46 * root.s)

        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        activeFocusOnTab: true
        Accessible.name: qsTr("Task view")
        Accessible.role: Accessible.Button
        Accessible.onPressAction: root.toggleOverview()
        onPressed: label.hideImmediately()
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton) {
                openMenu(mouse.x, mouse.y);
            } else {
                root.toggleOverview();
            }
        }

        Keys.onReturnPressed: root.toggleOverview()
        Keys.onEnterPressed: root.toggleOverview()
        Keys.onSpacePressed: root.toggleOverview()
        Keys.onMenuPressed: openMenu(width / 2, height / 2)

        // It opens in a window of its own, above the taskbar, as the
        // taskbar is too short to hold it. On a rail at the left or right it
        // opens beside the bar instead, level with where it was clicked.
        function openMenu(px: real, py: real): void {
            menu.entries = [
                { text: qsTr("Task view"), icon: "multitasking", shortcut: "Win+Tab", run: () => root.toggleOverview() },
                { text: qsTr("Multitasking settings"), icon: "menu-settings", run: () => root.openSettings() }
            ];
            if (WildOS.TaskbarStyle.vertical) {
                const at = WildOS.TaskbarStyle.popupPosition(button, menu.implicitWidth, menu.implicitHeight, px, py);
                menu.x = Math.round(at.x);
                menu.y = Math.round(at.y);
            } else {
                const scene = button.mapToItem(null, 0, 0);
                menu.x = Math.round(px - menu.implicitWidth / 2);
                menu.y = Math.round(-scene.y - 12 - menu.implicitHeight);
            }
            menu.open();
        }

        UI.Menu {
            id: menu
            popupType: T.Popup.Window
            minimumWidth: 220
        }

        // This widget is its own button, with no compact form for the
        // taskbar to hang a hover label on, so it brings its own: the same
        // plain label every other taskbar item shows, in Plasma's tooltip
        // because only that can leave the taskbar's window.
        PlasmaCore.ToolTipArea {
            id: label
            anchors.fill: parent
            mainText: root.toolTipMainText
            textFormat: Text.PlainText
            location: Plasmoid.location
            // Rounded up and never shortened, or the last letters are cut.
            mainItem: Item {
                implicitWidth: Math.ceil(tipLabel.implicitWidth)
                implicitHeight: Math.ceil(tipLabel.implicitHeight)

                UI.Label {
                    id: tipLabel
                    leftPadding: 8
                    rightPadding: 8
                    topPadding: 6
                    bottomPadding: 6
                    size: 12
                    elide: Text.ElideNone
                    text: root.toolTipMainText
                }
            }
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.round(40 * root.s)
            height: Math.round(40 * root.s)
            radius: 8 * root.s
            // Fades in on hover and clears at once, so moving along a list
            // never lights two items. It comes before the colour so it sees
            // the change in hover first.
            Behavior on color {
                enabled: button.containsMouse
                ColorAnimation { duration: UI.Style.hoverDuration }
            }
            color: button.pressed ? UI.Style.surfacePressed : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear

            // Clicking never focuses the button, so this only shows when
            // the keyboard reached it.
            UI.FocusRing {
                visible: button.activeFocus
            }
        }

        property real glyphScale: 1

        onPressedChanged: {
            if (pressed && !UI.Style.reducedMotion) {
                dip.restart();
            }
        }

        SequentialAnimation {
            id: dip
            NumberAnimation { target: button; property: "glyphScale"; to: 0.86; duration: Math.round(UI.Style.motionFast / 3); easing: UI.Style.easeOut }
            NumberAnimation { target: button; property: "glyphScale"; to: 1; duration: UI.Style.motionFast - Math.round(UI.Style.motionFast / 3); easing: UI.Style.easeOut }
        }

        Kirigami.Icon {
            anchors.centerIn: parent
            width: Math.round(26 * root.s)
            height: Math.round(26 * root.s)
            roundToIconSize: false
            source: Plasmoid.icon
            scale: button.glyphScale
        }
    }
}
