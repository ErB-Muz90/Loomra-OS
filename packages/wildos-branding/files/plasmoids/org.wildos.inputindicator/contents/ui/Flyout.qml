pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import org.kde.ksvg as KSvg
import WildOS.UI as UI

// Windows 11's input flyout: each keyboard and typing method as a row with
// its short language and full name, the one in use lit and marked with the
// accent bar, then More keyboard settings. Plasma's theme draws the glass;
// sizes are the outer edge less the theme's frame, as the phone flyout.
FocusScope {
    id: flyout

    required property var indicator

    readonly property int flyoutWidth: 320
    readonly property int glassBorder: 1
    readonly property int pad: 6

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
    readonly property real glassHeight: 2 * (glassBorder + pad) + body.implicitHeight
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
            flyout.indicator.expanded = false;
            event.accepted = true;
        }
    }

    // Rows by number, the last being More keyboard settings.
    // Opening it by mouse shows no focus ring; the arrow keys do.
    function focusRow(index: int, reason: int): void {
        const row = index === choices.count ? more : choices.itemAt(index);
        if (row) {
            row.forceActiveFocus(reason);
        }
    }

    // The keyboard starts on the one in use, as on Windows, so Up or Down
    // and Enter switch without the mouse. The flyout is first made as it
    // opens, after the change, so that time is caught on completion.
    Component.onCompleted: {
        if (indicator.expanded) {
            Qt.callLater(focusRow, Math.max(0, indicator.current), Qt.OtherFocusReason);
        }
    }
    Connections {
        target: flyout.indicator
        function onExpandedChanged() {
            if (flyout.indicator.expanded) {
                flyout.focusRow(Math.max(0, flyout.indicator.current), Qt.OtherFocusReason);
            }
        }
    }

    ColumnLayout {
        id: body
        x: flyout.glassBorder + flyout.pad - flyout.edgeLeft
        y: flyout.glassBorder + flyout.pad - flyout.edgeTop
        width: flyout.innerWidth
        spacing: 2

        Repeater {
            id: choices
            model: flyout.indicator.layouts

            delegate: Choice {
                required property var modelData
                required property int index

                Layout.fillWidth: true
                code: modelData.language
                title: modelData.name
                selected: index === flyout.indicator.current
                Keys.onUpPressed: flyout.focusRow(index - 1, Qt.TabFocusReason)
                Keys.onDownPressed: flyout.focusRow(index + 1, Qt.TabFocusReason)
                onClicked: flyout.indicator.choose(index)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            implicitHeight: 1
            color: UI.Style.divider
        }

        Choice {
            id: more
            Layout.fillWidth: true
            title: qsTr("More keyboard settings")
            Keys.onUpPressed: flyout.focusRow(choices.count - 1, Qt.TabFocusReason)
            onClicked: flyout.indicator.openSettings()
        }
    }

    // One row: the short language in a fixed column so the names line up,
    // then the full name. The row in use has the selected fill and the
    // accent bar at its left edge, as Windows marks the current one.
    component Choice: T.AbstractButton {
        id: choice

        property string code
        property string title
        property bool selected: false

        implicitHeight: 44
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.role: Accessible.Button
        Accessible.name: title
        Accessible.checkable: code.length > 0
        Accessible.checked: selected
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()

        background: Rectangle {
            radius: 8
            Behavior on color {
                enabled: choice.hovered
                ColorAnimation { duration: UI.Style.hoverDuration }
            }
            color: choice.down ? UI.Style.surfacePressed : choice.hovered ? UI.Style.surfaceHover : choice.selected ? UI.Style.surfaceSelected : UI.Style.surfaceHoverClear

            Rectangle {
                visible: choice.selected
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 16
                radius: 1.5
                color: UI.Style.accent
            }

            UI.FocusRing {
                visible: choice.visualFocus
                anchors.margins: 2
                targetRadius: 6
            }
        }

        contentItem: RowLayout {
            spacing: 12

            UI.Label {
                visible: choice.code.length > 0
                Layout.leftMargin: 14
                Layout.preferredWidth: 34
                text: choice.code
                size: 12
                font.weight: UI.Style.weightSemiBold
            }

            UI.Label {
                Layout.fillWidth: true
                Layout.leftMargin: choice.code.length > 0 ? 0 : 14
                Layout.rightMargin: 14
                text: choice.title
                size: 14
                elide: Text.ElideRight
            }
        }
    }
}
