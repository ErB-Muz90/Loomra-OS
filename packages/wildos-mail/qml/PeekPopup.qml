import QtQuick
import QtQuick.Controls as QQC
import WildOS.UI as UI

// Calendar's cards and small pop-ups: the glass, edge and shadow of Mail's
// menus (UI.Menu, ComposePopup), and the menus' fade in and quicker fade
// out, so nothing pops up flat and unannounced.
QQC.Popup {
    id: popup

    property real panelRadius: 10

    background: UI.BoxShadow {
        radius: popup.panelRadius
        surfaceColor: UI.Style.glassMenu
        borderWidth: 1
        borderColor: UI.Style.borderContextMenu
        color: UI.Style.shadowContextMenu
        verticalOffset: 20
        blur: 1.0
        blurMax: 50
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
            NumberAnimation { property: "scale"; from: UI.Style.reducedMotion ? 1 : 0.97; to: 1; duration: UI.Style.motionNormal; easing: UI.Style.easeOut }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: UI.Style.motionFast; easing.type: UI.Style.easeExit }
    }
}
