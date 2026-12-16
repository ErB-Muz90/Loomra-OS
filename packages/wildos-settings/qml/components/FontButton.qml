import QtQuick
import WildOS.Settings
import WildOS.UI as UI

// The system font's name, on the button that opens the font list; shown in
// Personalisation and on the Fonts page.
UI.Button {
    text: System.fontFamily
    // A font's name is shown as it is, never read for an access key.
    accessKeys: false
    Accessible.name: qsTr("Font, %1").arg(System.fontFamily)
}
