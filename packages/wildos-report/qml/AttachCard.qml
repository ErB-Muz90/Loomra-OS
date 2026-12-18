import QtQuick
import QtQuick.Layouts
import WildOS.Report
import WildOS.UI as UI

// A small window kept above the browser while the issue is finished there,
// in the bottom right corner, holding the zip to drag in. The main window is
// behind the browser by then, and its dialog with it. It goes once the
// person says the zip is in, closes it, or the zip shows up on the issue.
UI.AppWindow {
    id: card

    property bool dismissed: false
    readonly property bool missing: Report.handoff === "posted" && Report.attachment === "missing"
    readonly property bool wanted: Report.handoff === "waiting" || missing
    readonly property int fit: Math.ceil(content.implicitHeight) + 36

    title: qsTr("Attach your report")
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    transientParent: null
    deep: true
    rememberSize: false
    width: 380
    height: fit
    minimumWidth: 380
    maximumWidth: 380
    minimumHeight: fit
    maximumHeight: fit

    // A new reason to show it brings it back after it was put away.
    onMissingChanged: if (missing) dismissed = false
    onWantedChanged: if (!wanted) dismissed = false
    onVisibleChanged: if (visible) Report.keepAbove(card)

    DragHandler {
        target: null
        onActiveChanged: if (active) card.startSystemMove()
    }

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 18
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Image {
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                source: "qrc:/qt/qml/WildOS/Report/data/wildos-report.svg"
                sourceSize.width: 40
                sourceSize.height: 40
            }
            UI.Label {
                Layout.fillWidth: true
                text: card.missing ? qsTr("Your report isn't on issue #%1 yet").arg(Report.postedNumber) : card.title
                font.weight: UI.Style.weightSemiBold
            }
            UI.IconButton {
                iconName: "close"
                tip: qsTr("Close")
                onClicked: card.dismissed = true
            }
        }
        UI.Label {
            Layout.fillWidth: true
            text: card.missing ? qsTr("Drag it into a comment on the issue, so the logs can be looked at.")
                : qsTr("Drag it into the description box on GitHub, and wait for it to upload before you submit.")
            size: 12.5
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            color: UI.Style.inkMuted
        }
        AttachTiles {
            zipUrl: Report.handoffZipUrl
            zipName: Report.handoffZip
            videoUrls: Report.handoffVideoUrls
            videoNames: Report.handoffVideos
            comment: card.missing
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 8

            UI.LinkButton {
                text: qsTr("Show in folder")
                size: 13
                onClicked: Report.showHandoffZip()
            }
            Item {
                Layout.fillWidth: true
            }
            UI.Button {
                visible: card.missing
                kind: "primary"
                text: qsTr("Open the issue")
                iconName: "external"
                onClicked: Report.viewPosted()
            }
            UI.Button {
                visible: !card.missing
                kind: "primary"
                text: qsTr("It's attached")
                onClicked: card.dismissed = true
            }
        }
    }
}
