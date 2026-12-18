import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.UI as UI

// What happens after Open GitHub. The issue is finished in the browser,
// where this app can't see; it only learns it was posted by finding it on
// GitHub, so until then it says what to do there rather than claiming
// anything was sent. `stage` is Report.handoff: opening, waiting, posted.
// Most issues used to go up without the zip, so the zip is a tile to drag
// straight from here into the browser, and the dialog stays until the
// person closes it or the zip is on the issue.
UI.Dialog {
    id: dialog

    property string stage
    property string zipName
    property url zipUrl
    property var videoNames: []
    property var videoUrls: []
    property int issueNumber
    property bool watching
    // Report.attachment: "missing" or "attached" once the issue is up.
    property string attachment

    signal showReport()
    signal openAgain()
    signal viewIssue()
    signal closeWindow()

    readonly property bool posted: stage === "posted"
    readonly property bool missing: posted && attachment === "missing"

    title: stage === "opening" ? qsTr("Opening GitHub in your browser")
        : missing ? qsTr("Your report isn't on the issue yet")
        : posted ? qsTr("Issue submitted")
        : qsTr("Finish in your browser")
    iconName: posted && !missing ? "check" : ""
    text: stage === "opening" ? qsTr("Saving the report to Downloads, then opening a new issue with your title and description filled in.")
        : missing ? qsTr("Issue #%1 is up, but without the report, so the logs can't be looked at. Drag it into a comment on the issue:").arg(issueNumber)
        : posted ? qsTr("Thank you. Your report is issue #%1 on GitHub. It's safe to close this window.").arg(issueNumber)
        : qsTr("Your title and description are filled in on the new issue page. To send it:")
    closePolicy: posted && !missing ? T.Popup.CloseOnEscape : T.Popup.NoAutoClose

    RowLayout {
        visible: dialog.stage === "opening"
        Layout.fillWidth: true
        Layout.topMargin: 4
        Layout.bottomMargin: 8
        spacing: 10

        UI.Spinner {
            size: 18
        }
        UI.Label {
            Layout.fillWidth: true
            text: qsTr("This takes a few seconds.")
            color: UI.Style.inkMuted
        }
    }

    ColumnLayout {
        visible: dialog.stage === "waiting"
        Layout.fillWidth: true
        spacing: 8

        Repeater {
            model: [
                qsTr("Sign in to GitHub if it asks."),
                dialog.videoNames.length === 0
                    ? qsTr("Drag the report below into the description box.")
                    : qsTr("Drag the report and the video below into the description box.")
            ]

            delegate: RowLayout {
                id: stepRow

                required property string modelData
                required property int index

                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    implicitWidth: 20
                    implicitHeight: 20
                    radius: 10
                    color: UI.Style.accentAlpha(0.14, 0.10)

                    UI.Label {
                        anchors.centerIn: parent
                        text: stepRow.index + 1
                        size: 11.5
                        font.weight: UI.Style.weightSemiBold
                        color: UI.Style.accentText
                    }
                }
                UI.Label {
                    Layout.fillWidth: true
                    text: stepRow.modelData
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    color: UI.Style.inkStatus
                }
            }
        }

        AttachTiles {
            Layout.leftMargin: 30
            Layout.topMargin: 2
            Layout.bottomMargin: 2
            zipUrl: dialog.zipUrl
            zipName: dialog.zipName
            videoUrls: dialog.videoUrls
            videoNames: dialog.videoNames
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                Layout.alignment: Qt.AlignTop
                implicitWidth: 20
                implicitHeight: 20
                radius: 10
                color: UI.Style.accentAlpha(0.14, 0.10)

                UI.Label {
                    anchors.centerIn: parent
                    text: "3"
                    size: 11.5
                    font.weight: UI.Style.weightSemiBold
                    color: UI.Style.accentText
                }
            }
            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Once it has uploaded, submit the issue.")
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                color: UI.Style.inkStatus
            }
        }

        // Wraps rather than widening the dialog when the two don't fit on
        // one line, as in Italian.
        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: 8

            UI.LinkButton {
                text: qsTr("Show the report in its folder")
                size: 13
                onClicked: dialog.showReport()
            }
            UI.LinkButton {
                text: qsTr("Open the issue page again")
                size: 13
                onClicked: dialog.openAgain()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 10

            UI.Spinner {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 1
                visible: dialog.watching
                size: 14
            }
            UI.Label {
                Layout.fillWidth: true
                text: dialog.watching
                    ? qsTr("This window will say when your issue is up. Closing it now is safe too: everything is in your browser and in Downloads.")
                    : qsTr("Once you've submitted it, you can close this window.")
                size: 12.5
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                color: UI.Style.inkMuted
            }
        }
    }

    ColumnLayout {
        visible: dialog.missing
        Layout.fillWidth: true
        spacing: 8

        AttachTiles {
            zipUrl: dialog.zipUrl
            zipName: dialog.zipName
            videoUrls: dialog.videoUrls
            videoNames: dialog.videoNames
            comment: true
        }
        UI.LinkButton {
            Layout.topMargin: 4
            text: qsTr("Show the report in its folder")
            size: 13
            onClicked: dialog.showReport()
        }
        UI.Label {
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: qsTr("This window will say when the report is on the issue.")
            size: 12.5
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            color: UI.Style.inkMuted
        }
    }

    // Close window closes it, so it stays at the right-hand end, as Close does
    // on Windows.
    primaryLast: true
    buttons: [
        UI.Button {
            visible: dialog.stage === "waiting"
            text: qsTr("Back to the report")
            onClicked: dialog.close()
        },
        UI.Button {
            visible: dialog.posted
            kind: dialog.missing ? "primary" : "secondary"
            text: dialog.missing ? qsTr("Open the issue") : qsTr("View issue")
            iconName: "external"
            onClicked: dialog.viewIssue()
        },
        UI.Button {
            visible: dialog.stage !== "opening"
            kind: dialog.missing ? "secondary" : "primary"
            text: qsTr("Close window")
            onClicked: dialog.closeWindow()
        }
    ]
}
