import QtQuick
import WildOS.Mail
import WildOS.UI as UI

// Work offline on the ribbon's Send / Receive tab, as Outlook has it: lit
// while on. It covers Mail, Calendar, People and Tasks together, so the
// same button is on each of their ribbons.
CommandButton {
    id: control

    text: qsTr("Work offline")
    tip: WorkOffline.active ? qsTr("Working offline. Turn off to connect again.") : qsTr("Stop Mail, Calendar, People and Tasks connecting until you turn this off")
    iconName: "offline"
    checked: WorkOffline.active
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: WorkOffline.active
    onClicked: WorkOffline.active = !WorkOffline.active

    background: Rectangle {
        id: fill
        radius: control.iconOnly ? UI.Style.radiusSm : UI.Style.radiusXs
        Behavior on color {
            enabled: control.hovered
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: control.down ? UI.Style.surfacePressed : WorkOffline.active ? UI.Style.surfaceSelected
            : control.hovered ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
        UI.FocusRing {
            visible: control.visualFocus
            targetRadius: fill.radius
        }
    }

    UI.Tooltip {
        visible: !control.iconOnly && control.hovered
        text: control.tip
    }
}
