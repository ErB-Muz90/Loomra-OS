import QtQuick
import WildOS.UI as UI

// A small mark after an app's name saying where it runs, so a Windows app
// and a Linux app with the same name can be told apart in search and All
// apps (wildorigins/wildos#227). Ordinary apps have no source and no mark.
// Each source has a glyph on a 12px grid and a word that screen readers
// say after the name.
UI.Glyph {
    id: tag

    // A key from Helpers.appSource.
    property string source
    // At 100% text size; it grows with the text like the name beside it.
    property real size: 12

    readonly property string text: {
        switch (source) {
        case "windows":
            //: Said by screen readers after a Windows app's name in Start: the app runs in Windows mode.
            return qsTr("Windows");
        default:
            return "";
        }
    }

    readonly property var shapes: ({
        // The four panes of the Windows logo.
        windows: "M0 0H5.5V5.5H0Z M6.5 0H12V5.5H6.5Z M0 6.5H5.5V12H0Z M6.5 6.5H12V12H6.5Z",
    })

    visible: text.length > 0
    width: visible ? UI.Style.px(size) : 0
    height: UI.Style.px(size)
    viewWidth: 12
    viewHeight: 12
    fillPath: shapes[source] ?? ""
    color: UI.Style.inkMuted
    Accessible.ignored: true
}
