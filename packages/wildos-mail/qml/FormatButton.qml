import QtQuick
import QtQuick.Templates as T
import WildOS.Mail
import WildOS.UI as UI

// A button on the new message's formatting bar: 30px square, an icon or a
// letter, lit in the accent while its format is on (bold where the cursor
// is, say). Set `menu` to open it on click.
T.AbstractButton {
    id: control

    property string iconName
    // A letter in place of an icon: the A of text colour and highlight.
    property string letter
    property color swatch: "transparent"
    property bool highlightSwatch: false
    property string tip
    property bool on: false
    property UI.Menu menu: null

    implicitWidth: 30
    implicitHeight: 30
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : UI.Style.disabledOpacity
    Accessible.role: Accessible.Button
    Accessible.name: tip
    Accessible.checked: on

    onClicked: if (menu) menu.popup(control, 0, control.height + 4)

    background: Rectangle {
        radius: UI.Style.radiusXs
        // Fades in on hover and clears at once, so moving along the bar
        // never lights two buttons.
        Behavior on color {
            enabled: control.hovered
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: control.down ? UI.Style.surfacePressed
            : control.on ? UI.Style.accentChip
            : control.hovered ? MailStyle.paneHover : MailStyle.paneHoverClear
        UI.FocusRing {
            visible: control.visualFocus
            targetRadius: parent.radius
        }
    }

    contentItem: Item {
        MailIcon {
            visible: control.letter.length === 0
            anchors.centerIn: parent
            name: control.iconName
            size: 16
            color: control.on ? UI.Style.accentText : UI.Style.iconInk
        }

        Rectangle {
            visible: control.letter.length > 0 && control.highlightSwatch
            anchors.centerIn: parent
            width: letterLabel.implicitWidth + 6
            height: 17
            radius: 2
            color: control.swatch
        }
        UI.Label {
            id: letterLabel
            visible: control.letter.length > 0
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.highlightSwatch ? 0 : -1
            text: control.letter
            size: 14
            font.weight: UI.Style.weightSemiBold
            color: control.highlightSwatch ? "#1c1e24" : UI.Style.ink
        }
        Rectangle {
            visible: control.letter.length > 0 && !control.highlightSwatch
            anchors.horizontalCenter: parent.horizontalCenter
            y: letterLabel.y + letterLabel.height - 1
            width: 12
            height: 3
            radius: 1
            color: control.swatch
        }
    }

    UI.Tooltip {
        visible: control.hovered && !control.down && control.tip.length > 0 && !(control.menu && control.menu.visible)
        text: control.tip
    }
}
