import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The tray button: the layout's 18 px glyph in a 44 px button with the
// hover and open fills of the other tray buttons.
MouseArea {
    id: button

    required property var arrange

    property bool wasExpanded: false

    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property bool vertical: WildOS.TaskbarStyle.vertical

    Layout.minimumWidth: visible ? Math.round(44 * s) : 0
    Layout.preferredWidth: Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: visible ? Math.round(44 * s) : 0
    Layout.preferredHeight: Layout.minimumHeight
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
        width: Math.round(44 * button.s)
        height: Math.round(44 * button.s)
        radius: 12 * button.s
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : button.arrange.expanded ? UI.Style.surfaceSelected
            : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    UI.Icon {
        anchors.centerIn: parent
        name: "arrange-" + button.arrange.layout
        size: Math.round(18 * button.s)
        color: UI.Style.iconInk
    }
}
