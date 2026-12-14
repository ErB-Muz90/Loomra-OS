pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// The arrange tile's chevron (ArrangeWindows.dc, board 4): the same six
// layouts as the taskbar's arrange flyout, as a page inside Quick Settings.
// Loaded by its file name, so a shell still running from before the update
// (without LayoutChooser) cannot stop the rest of Quick Settings loading.
FocusScope {
    id: page

    required property var quick
    readonly property var arrange: quick.arrange

    signal back()

    function focusFirst(): void {
        header.backButton.forceActiveFocus(Qt.TabFocusReason);
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        PageHeader {
            id: header
            Layout.fillWidth: true
            title: qsTr("Arrange this desktop")
            onBack: page.back()
        }

        UI.LayoutChooser {
            Layout.fillWidth: true
            Layout.topMargin: 4
            current: page.arrange ? page.arrange.layout : "Off"
            onChosen: kind => {
                if (page.arrange) {
                    page.arrange.setLayout(kind);
                }
                page.back();
            }
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
