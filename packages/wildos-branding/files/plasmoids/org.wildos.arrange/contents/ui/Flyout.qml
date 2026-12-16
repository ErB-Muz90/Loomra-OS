pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import org.kde.ksvg as KSvg
import WildOS.UI as UI

// "Arrange this desktop": the six layouts and Arrange by hand in the Quick
// Settings frame (400 wide, 20 padding), ending in the 56 px band with the
// way to Settings, as Quick Settings ends. Plasma's theme draws the glass;
// sizes are the outer edge less the theme's frame.
FocusScope {
    id: flyout

    required property var arrange

    readonly property int flyoutWidth: 400
    readonly property int glassBorder: 1
    readonly property int pad: 20
    readonly property int footerHeight: 56

    KSvg.FrameSvgItem {
        id: frame
        imagePath: "dialogs/background"
        visible: false
    }

    readonly property real edgeLeft: frame.margins.left
    readonly property real edgeRight: frame.margins.right
    readonly property real edgeTop: frame.margins.top
    readonly property real edgeBottom: frame.margins.bottom
    readonly property real innerWidth: flyoutWidth - 2 * (glassBorder + pad)
    readonly property real glassHeight: 2 * glassBorder + pad + body.implicitHeight + 10 + footerHeight
    readonly property real contentWidth: flyoutWidth - edgeLeft - edgeRight
    readonly property real contentHeight: glassHeight - edgeTop - edgeBottom

    Layout.minimumWidth: contentWidth
    Layout.preferredWidth: contentWidth
    Layout.maximumWidth: contentWidth
    Layout.minimumHeight: contentHeight
    Layout.preferredHeight: contentHeight
    Layout.maximumHeight: contentHeight
    UI.NoPopupResize {}

    focus: true

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            flyout.arrange.expanded = false;
            event.accepted = true;
        }
    }

    ColumnLayout {
        id: body
        x: flyout.glassBorder + flyout.pad - flyout.edgeLeft
        y: flyout.glassBorder + flyout.pad - flyout.edgeTop
        width: flyout.innerWidth
        spacing: 0

        UI.Label {
            Layout.bottomMargin: 14
            text: qsTr("Arrange this desktop")
            size: 14
            font.weight: UI.Style.weightSemiBold
        }

        UI.LayoutChooser {
            Layout.fillWidth: true
            current: flyout.arrange.layout
            onChosen: kind => flyout.arrange.choose(kind)
        }
    }

    // The band Quick Settings ends with.
    Rectangle {
        x: flyout.glassBorder - flyout.edgeLeft
        y: flyout.glassHeight - flyout.glassBorder - flyout.footerHeight - flyout.edgeTop
        width: flyout.flyoutWidth - 2 * flyout.glassBorder
        height: flyout.footerHeight
        color: UI.Style.surfaceBand

        UI.Label {
            anchors.left: parent.left
            anchors.leftMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Arrange windows settings")
            size: 13
            color: UI.Style.inkMuted
        }

        T.AbstractButton {
            id: cog
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            implicitWidth: 36
            implicitHeight: 36
            hoverEnabled: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Arrange windows settings")
            onClicked: flyout.arrange.openSettings()

            background: Rectangle {
                radius: 10
                color: cog.down ? UI.Style.surfacePressed : cog.hovered ? UI.Style.surfaceHover : UI.Style.surfaceHoverClear

                UI.FocusRing {
                    visible: cog.visualFocus
                    targetRadius: 10
                }
            }

            contentItem: Item {
                UI.Icon {
                    anchors.centerIn: parent
                    name: "cog"
                    size: 18
                    color: UI.Style.iconInk
                }
            }
        }
    }
}
