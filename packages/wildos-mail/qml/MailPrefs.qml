pragma Singleton

import QtCore
import QtQuick
import WildOS.UI as UI

// Settings > Layout's choices, read by the list and the reading
// pane alike, so a change shows everywhere at once.
Settings {
    category: "Layout"
    // "roomy", "cosy" or "compact", Outlook's names for the list's spacing.
    property string density: "cosy"
    // The list's and the reading pane's text, 85% to 130%.
    property real textScale: 1
    // The buttons a message shows while the pointer is on it, up to four,
    // in this order.
    property var quickActions: ["archive", "delete", "flag", "read"]
    // "" follows Loomra OS; "light" or "dark" holds Mail to one.
    property string theme: ""
    onThemeChanged: UI.Theme.appScheme = theme
    Component.onCompleted: UI.Theme.appScheme = theme
}
