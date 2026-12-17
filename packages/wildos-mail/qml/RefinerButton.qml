import QtQuick
import QtQuick.Templates as T
import WildOS.Mail
import WildOS.UI as UI

// One of the buttons under the search box that narrow the results
// (MailSearch board): 30px, a hairline edge, and the accent's soft fill
// with accent text while it narrows. One with a menu shows a small
// chevron and opens the menu on click.
T.AbstractButton {
    id: control

    property bool active: false
    property string iconName
    property UI.Menu menu: null
    // A menu filled just before it opens shows the chevron too.
    property bool chevron: menu !== null

    implicitHeight: 30
    implicitWidth: row.implicitWidth + 20
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: chevron ? Accessible.ButtonMenu : Accessible.CheckBox
    Accessible.checkable: !chevron
    Accessible.checked: active
    Accessible.name: text

    onClicked: if (menu) menu.popup(control, 0, control.height + 4)

    background: Rectangle {
        radius: UI.Style.radiusXs
        Behavior on color {
            enabled: control.hovered
            ColorAnimation { duration: UI.Style.hoverDuration }
        }
        color: control.active ? (control.down ? UI.Style.accentSelected : UI.Style.accentChip)
            : control.down ? UI.Style.surfacePressed : control.hovered ? MailStyle.paneHover : MailStyle.paneHoverClear
        border.width: control.active ? 0 : 1
        border.color: UI.Style.borderControl
        UI.FocusRing {
            visible: control.visualFocus
            targetRadius: parent.radius
        }
    }

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6

            MailIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: control.iconName.length > 0
                name: control.iconName
                size: 14
                color: control.active ? UI.Style.accentText : UI.Style.iconInk
            }
            UI.Label {
                anchors.verticalCenter: parent.verticalCenter
                text: control.text
                size: 13.5
                color: control.active ? UI.Style.accentText : UI.Style.ink
            }
            MailIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: control.chevron
                name: "chevron-down"
                size: 12
                color: control.active ? UI.Style.accentText : UI.Style.iconMuted
            }
        }
    }
}
