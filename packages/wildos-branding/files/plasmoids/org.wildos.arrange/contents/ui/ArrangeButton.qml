import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The tray button: the layout's glyph, set exactly as the phone icon is
// (PhoneButton.qml), since both sit just before Wi-Fi, sound and battery
// (quick settings), whose glyphs are 30 px apart centre to centre. Centred
// in a 44 px button it stood 38 px from Wi-Fi; in a 27 px box with the
// glyph moved toward quick settings it is one 30 px step away, with the
// tray icons' 32 by 40 hover.
MouseArea {
    id: button

    required property var arrange

    property bool wasExpanded: false

    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property bool vertical: WildOS.TaskbarStyle.vertical
    readonly property int box: Math.round(27 * s)
    // From the glyph's centre to the box's edge facing quick settings: one
    // 30 px step less the panel's 4 px gap, the 12 px padding and half of
    // an 18 px glyph.
    readonly property int toEdge: Math.round((30 - 12 - 9) * s) - 4
    readonly property real shift: box / 2 - toEdge

    Layout.minimumWidth: visible ? (vertical ? 0 : box) : 0
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: visible ? (vertical ? box : Math.round(44 * s)) : 0
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY
    visible: arrange.wanted

    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Arrange windows, %1").arg(arrange.titles[arrange.layout] || "")

    // Remembering the state at press time stops a click that closes the
    // flyout (it loses focus first) from opening it again straight away.
    onPressed: wasExpanded = arrange.expanded
    onClicked: arrange.expanded = !wasExpanded

    Rectangle {
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: button.vertical ? 0 : button.shift
        anchors.verticalCenterOffset: button.vertical ? button.shift : 0
        width: Math.round((button.vertical ? 40 : 32) * button.s)
        height: Math.round((button.vertical ? 32 : 40) * button.s)
        radius: 8
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : button.arrange.expanded ? UI.Style.surfaceSelected
            : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    UI.Icon {
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: button.vertical ? 0 : button.shift
        anchors.verticalCenterOffset: button.vertical ? button.shift : 0
        name: "arrange-" + button.arrange.layout
        size: Math.round(18 * button.s)
        color: UI.Style.iconInk
    }
}
