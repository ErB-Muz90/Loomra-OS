import QtQuick
import QtQuick.Templates as T
import WildOS.Mail
import WildOS.UI as UI

// A button in Mail's command bar (MailMicrosoft.dc): 34px, icon and label
// in 13px ink, no fill until hovered. The icon is ink too: the accent is
// for the main button only. Set `menu` to open it on click.
T.AbstractButton {
    id: control

    property string iconName
    property bool iconOnly: false
    property string tip: text
    property UI.Menu menu: null
    property color iconColor: UI.Style.iconInk
    property real iconSize: 17
    // Turns the icon while a sync runs, as the Updates icon does.
    property bool spinning: false
    // Its width with the name showing, even while only the icon does, and
    // with only the icon: what Mail's ribbon measures to decide which names
    // fit. A button that folds first loses its name before the others.
    readonly property real labelledWidth: text.length > 0 ? (iconName.length > 0 ? iconSize + row.spacing : 0) + label.implicitWidth + 20 : implicitWidth
    property bool foldsFirst: false
    readonly property real foldedWidth: foldsFirst ? 34 : labelledWidth

    implicitHeight: 34
    implicitWidth: iconOnly ? 34 : row.implicitWidth + 20
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : 0.45
    Accessible.name: tip

    onClicked: if (menu) menu.popup(control, 0, control.height + 4)

    background: Rectangle {
        radius: control.iconOnly ? UI.Style.radiusSm : UI.Style.radiusXs
        // Fades in on hover and clears at once, so moving along a list
        // never lights two items. It comes before the colour so it sees
        // the change in hover first.
        Behavior on color {
            enabled: control.hovered
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: control.down ? UI.Style.surfacePressed : control.hovered ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
        UI.FocusRing {
            visible: control.visualFocus
            targetRadius: parent.radius
        }
    }

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 7

            // Sync turns with the Updates orbit, the same ring the taskbar's
            // Updates icon and Settings > Updates draw, and closes into a
            // tick for a moment when it finishes.
            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: control.iconSize
                height: control.iconSize
                visible: control.iconName.length > 0

                readonly property bool orbit: control.spinning || doneHold.running

                MailIcon {
                    id: icon
                    anchors.centerIn: parent
                    name: control.iconName
                    size: control.iconSize
                    color: control.iconColor
                    visible: !parent.orbit
                }

                UI.UpdateOrbit {
                    anchors.fill: parent
                    visible: parent.orbit
                    color: control.iconColor
                    stage: control.spinning ? "checking" : "done"
                }

                Timer {
                    id: doneHold
                    interval: 1500
                }
                Connections {
                    target: control
                    function onSpinningChanged() {
                        if (control.spinning) {
                            doneHold.stop();
                        } else {
                            doneHold.restart();
                        }
                    }
                }
            }

            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                visible: !control.iconOnly
                text: control.text
                color: UI.Style.ink
                font.family: UI.Style.fontFamily
                font.letterSpacing: UI.Style.tracking(UI.Style.px(13))
                font.pixelSize: UI.Style.px(13)
            }
        }
    }

    UI.Tooltip {
        visible: control.iconOnly && control.hovered && control.tip.length > 0
        text: control.tip
    }
}
