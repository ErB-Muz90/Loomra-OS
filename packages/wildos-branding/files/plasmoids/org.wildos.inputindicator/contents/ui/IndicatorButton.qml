import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI
import org.wildos.shell as WildOS

// The label on the taskbar: the language over the country, both the same
// size as on Windows 11, in a 44 px tall button with the hover shape of
// quick settings and the clock beside it. A Small taskbar has room for one
// line, the language, as the clock drops its date there. On a rail down the
// left or right edge the label is centred, in the rail's own text size.
MouseArea {
    id: button

    required property var indicator

    property bool wasExpanded: false

    readonly property real s: WildOS.TaskbarStyle.scale
    readonly property bool vertical: WildOS.TaskbarStyle.vertical
    // The clock's text sizes (ClockButton.qml), so the two read as one row.
    readonly property real textScale: (11 + 0.03 * WildOS.TaskbarStyle.height) / (11 + 0.03 * 52)
    readonly property real railSize: (8.5 + 0.05 * WildOS.TaskbarStyle.height) * 0.9
    readonly property real textSize: vertical ? railSize : 12 * textScale
    readonly property var layout: indicator.layout
    readonly property bool twoLines: !WildOS.TaskbarStyle.small && layout !== null && layout.country.length > 0

    Layout.minimumWidth: visible ? (vertical ? 0 : Math.max(Math.round(36 * s), label.implicitWidth + Math.round(20 * s))) : 0
    Layout.preferredWidth: vertical ? -1 : Layout.minimumWidth
    Layout.maximumWidth: vertical ? Number.POSITIVE_INFINITY : Layout.minimumWidth
    Layout.minimumHeight: visible ? (vertical ? Math.max(Math.round(36 * s), label.implicitHeight + Math.round(16 * s)) : Math.round(44 * s)) : 0
    Layout.preferredHeight: vertical ? Layout.minimumHeight : -1
    Layout.maximumHeight: vertical ? Layout.minimumHeight : Number.POSITIVE_INFINITY
    visible: indicator.wanted

    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Input indicator")
    Accessible.description: layout ? layout.name : ""

    // Remembering the state at press time stops a click that closes the
    // flyout (it loses focus first) from opening it again straight away.
    onPressed: wasExpanded = indicator.expanded
    onClicked: indicator.expanded = !wasExpanded

    Rectangle {
        anchors.centerIn: parent
        width: button.vertical ? Math.min(parent.width, Math.round(44 * button.s)) : parent.width
        height: button.vertical ? parent.height : Math.round(44 * button.s)
        radius: 12 * button.s
        // Fades in on hover and clears at once, so moving along the bar
        // never lights two items.
        Behavior on color {
            enabled: button.containsMouse
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: button.pressed ? UI.Style.surfacePressed : button.indicator.expanded ? UI.Style.surfaceSelected : button.containsMouse ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear
    }

    ColumnLayout {
        id: label
        anchors.centerIn: parent
        spacing: 1

        UI.Label {
            Layout.alignment: Qt.AlignHCenter
            text: button.layout ? button.layout.language : ""
            size: button.textSize
        }

        UI.Label {
            visible: button.twoLines
            Layout.alignment: Qt.AlignHCenter
            text: button.layout ? button.layout.country : ""
            size: button.textSize
        }
    }
}
