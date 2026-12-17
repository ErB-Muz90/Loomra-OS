pragma Singleton

import QtQuick
import WildOS.UI as UI

// The colours Mail, Calendar, People and Tasks share, so every page sits
// the same way on the window (MailMicrosoftLight.dc, MailPeopleLight.dc,
// MailTasksLight.dc): the side column on the Mica itself, and the ribbon,
// lists, message, compose and details as panes on it.
QtObject {
    // Light panes are white over the grey Mica, as Windows 11's are; dark
    // mode and high contrast keep the soft layer.
    readonly property color pane: UI.Style.dark || UI.Style.contrast ? UI.Style.surfaceRest : UI.Style.surfaceRaised
    // A pane's colour made solid, for what draws mail under the text.
    readonly property color paneSolid: Qt.tint(UI.Style.windowOpaque, pane)
    // Style's light hover is white, which a white pane would hide; the
    // message list's darker step works on every pane.
    readonly property color paneHover: UI.Style.contrast ? UI.Style.surfaceHover : UI.Style.layer(0.05, false, 0.04)
    readonly property color paneHoverClear: Qt.alpha(paneHover, 0)
}
