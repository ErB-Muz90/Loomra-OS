import QtQuick
import WildOS.Settings
import WildOS.UI as UI

// One check on the Anti-cheat page (AcNeeds.dc): its mark, what it is, its
// state in words, and Fix when Loomra OS can help with it. A description with
// bold words in it (the one-time code on AcWaiting.dc) goes in
// richDescription instead, under the title.
UI.SettingRow {
    id: row

    property string kind: "checking"
    property string richDescription
    property bool fixable: false
    property bool accentStatus: false

    signal fix()

    AcPalette {
        id: colours
    }

    minHeight: 62
    leading: AcStatusDot {
        anchors.verticalCenter: parent.verticalCenter
        kind: row.kind
    }
    statusColor: row.kind === "fix" ? colours.amberText : row.accentStatus ? UI.Style.accentText : UI.Style.inkMuted
    below: UI.Label {
        visible: row.richDescription.length > 0
        width: parent ? parent.width : 0
        text: row.richDescription
        textFormat: Text.StyledText
        size: 12
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    UI.Button {
        visible: row.fixable
        anchors.verticalCenter: parent.verticalCenter
        implicitHeight: 32
        text: qsTr("Fix")
        Accessible.name: qsTr("Fix %1").arg(row.title)
        onClicked: row.fix()
    }
}
