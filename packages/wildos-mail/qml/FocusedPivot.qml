import QtQuick
import QtQuick.Templates as T
import WildOS.Mail
import WildOS.UI as UI

// Outlook's Focused and Other over the Inbox: two words, the one on view
// in semibold ink with an accent bar under it that slides across.
Item {
    id: pivot

    implicitWidth: row.width
    implicitHeight: 32

    Row {
        id: row
        height: parent.height
        spacing: 20

        Repeater {
            id: tabs
            model: [
                { other: false, name: qsTr("Focused") },
                { other: true, name: qsTr("Other") }
            ]
            delegate: T.AbstractButton {
                id: tab
                required property var modelData
                readonly property bool current: Focused.showingOther === modelData.other
                height: row.height
                implicitWidth: label.implicitWidth
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.name
                Accessible.selected: current
                onClicked: Focused.showingOther = modelData.other

                contentItem: Item {}
                background: Item {
                    UI.Label {
                        id: label
                        anchors.verticalCenter: parent.verticalCenter
                        text: tab.modelData.name
                        size: 14
                        font.weight: tab.current ? UI.Style.weightSemiBold : Font.Normal
                        color: tab.current || tab.hovered ? UI.Style.ink : UI.Style.inkMuted
                    }
                    UI.FocusRing {
                        visible: tab.visualFocus
                    }
                }
            }
        }
    }

    Rectangle {
        readonly property Item target: tabs.count === 2 ? tabs.itemAt(Focused.showingOther ? 1 : 0) : null
        x: target ? target.x : 0
        width: target ? target.width : 0
        y: pivot.height - height
        height: 3
        radius: 1.5
        color: UI.Style.accent
        Behavior on x {
            NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut }
        }
        Behavior on width {
            NumberAnimation { duration: UI.Style.motionFast; easing: UI.Style.easeOut }
        }
    }
}
