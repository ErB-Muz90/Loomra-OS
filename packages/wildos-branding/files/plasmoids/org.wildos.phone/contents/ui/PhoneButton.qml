import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The taskbar's phone icon: the outline phone in white, dimmed while the
// phone is out of reach. The same 32 by 40 hover as the tray's icons.
//
// It sits just before Wi-Fi, sound and battery (quick settings), in a
// button as long as its hover. Moved one 30 px step from Wi-Fi, its hover
// covered the rounded end of quick settings whenever both were lit.
MouseArea {
    id: button

    required property var phone

    property bool wasExpanded: false

    // The taskbar's size: 1 at Standard, the button in proportion.
    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property bool vertical: WildOS.TaskbarStyle.vertical
    readonly property int box: Math.round(32 * s)

    Layout.minimumWidth: visible ? (vertical ? 0 : box) : 0
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: visible ? (vertical ? box : Math.round(44 * s)) : 0
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY
    visible: phone.link.paired

    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: phone.summary

    onPressed: wasExpanded = phone.expanded
    onClicked: phone.expanded = !wasExpanded

    Rectangle {
        anchors.centerIn: parent
        width: Math.round((button.vertical ? 40 : 32) * button.s)
        height: Math.round((button.vertical ? 32 : 40) * button.s)
        radius: 8
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : button.phone.expanded ? UI.Style.surfaceSelected : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    UI.Icon {
        anchors.centerIn: parent
        name: "phone"
        size: 17 * button.s
        strokeWidth: 1.9
        color: UI.Style.dark ? "#ffffff" : UI.Style.iconInk
        opacity: button.phone.link.reachable ? 1 : 0.55
    }
}
