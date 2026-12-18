import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// The note over the picture ("Playing from 12:34, where you left off"),
// like Media Player's resume note: the look of the shared UI.Toast, gone
// after 4 seconds unless the pointer rests on it, with an X to send it
// away sooner. Only its two buttons take the pointer, so a click on the
// note itself still lands on the picture or the controls under it. Neither
// button takes keyboard focus, so Space keeps playing and pausing.
Rectangle {
    id: toast

    property string text
    property string actionText
    property bool shown: false

    signal actionClicked()

    function show(message, action) {
        text = message;
        actionText = action ?? "";
        shown = true;
        if (!hover.hovered) {
            hideTimer.restart();
        }
    }

    function hide() {
        hideTimer.stop();
        shown = false;
    }

    implicitWidth: row.implicitWidth + 16 + 8
    width: parent ? Math.min(implicitWidth, 560, parent.width - 24) : implicitWidth
    implicitHeight: actionText.length > 0 ? 52 : 44
    radius: UI.Style.radiusMd
    color: UI.Style.glassMenu
    border.width: 1
    border.color: UI.Style.borderMenu
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity {
        id: fade
        NumberAnimation {
            duration: UI.Style.motionNormal
            easing.type: fade.targetValue > 0 ? Easing.BezierSpline : UI.Style.easeExit
            easing.bezierCurve: UI.Style.easeOutCurve
        }
    }
    transform: Translate {
        y: (1 - toast.opacity) * UI.Style.travelSmall
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text

    UI.BoxShadow {
        z: -1
        anchors.fill: parent
        radius: toast.radius
        surfaceColor: toast.color
        cutOut: true
        color: UI.Style.shadowTooltip
        verticalOffset: UI.Style.shadowTooltipOffset
        blur: 1.0
        blurMax: UI.Style.shadowTooltipBlur
        ambientColor: UI.Style.shadowAmbient
    }

    HoverHandler {
        id: hover
        onHoveredChanged: {
            if (hovered) {
                hideTimer.stop();
            } else if (toast.shown) {
                hideTimer.restart();
            }
        }
    }

    Timer {
        id: hideTimer
        interval: 4000
        onTriggered: toast.shown = false
    }

    RowLayout {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 16
        width: parent.width - 16 - 8
        spacing: 8

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 380
            elide: Text.ElideRight
            text: toast.text
        }

        UI.Button {
            visible: toast.actionText.length > 0
            Layout.leftMargin: 4
            size: "small"
            focusPolicy: Qt.NoFocus
            text: toast.actionText
            onClicked: {
                toast.hide();
                toast.actionClicked();
            }
        }

        UI.IconButton {
            implicitWidth: 28
            implicitHeight: 28
            iconName: "close"
            iconSize: 14
            focusPolicy: Qt.NoFocus
            tip: qsTr("Close")
            onClicked: toast.hide()
        }
    }
}
