import QtQuick
import WildOS.Settings
import WildOS.UI as UI

// One line of Storage's breakdown, as Windows 11 draws it: what it is, its
// size on the right and a thin bar under the title for its share.
UI.SettingRow {
    id: row

    property real bytes: 0
    // Its share of the bar, 0 to 1; below 0 there is no bar.
    property real share: -1
    // Instead of the size: "Not counted" and the like.
    property string sizeText: ""

    below: UsageBar {
        visible: row.share >= 0
        width: Math.min(row.width * 0.45, 320)
        implicitHeight: 4
        value: Math.max(row.share, row.share > 0 ? 0.012 : 0)
        fill: UI.Style.accent
    }

    UI.Label {
        anchors.verticalCenter: parent.verticalCenter
        text: row.sizeText.length > 0 ? row.sizeText : System.formatBytes(row.bytes)
        size: 13.5
        font.features: ({ "tnum": 1 })
        color: row.sizeText.length > 0 ? UI.Style.inkMuted : UI.Style.ink
    }
}
