import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// The thin line between groups of ribbon commands.
Rectangle {
    implicitWidth: 1
    implicitHeight: 22
    Layout.leftMargin: 6
    Layout.rightMargin: 6
    // With its margins, for Mail's ribbon measuring its commands.
    readonly property real labelledWidth: implicitWidth + 12
    readonly property real foldedWidth: labelledWidth
    color: UI.Style.borderSubtle
}
