import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import WildOS.AppBridge
import WildOS.UI as UI

// "Do you want to run this file?" before a Linux program, script or
// installer that didn't come from the Store runs, as Windows asks before a
// downloaded .exe. The same glass dialog as the AppImage installer.
Window {
    id: root

    property string backdrop
    readonly property bool preview: backdrop.length > 0
    readonly property int margin: 100
    readonly property int dialogWidth: 640
    readonly property bool asking: RunFile.state === "ask"
    readonly property bool terminal: RunFile.kind !== "program"

    readonly property int wantedWidth: preview ? 1440 : dialogWidth + margin * 2
    readonly property int wantedHeight: preview ? 900 : dialog.height + margin * 2 + 40
    width: wantedWidth
    height: wantedHeight
    onWantedWidthChanged: holdSize()
    onWantedHeightChanged: holdSize()

    // As Main.qml: held to the size the card needs, the limit in the way
    // moving first.
    function holdSize(): void {
        if (wantedWidth >= maximumWidth) {
            maximumWidth = wantedWidth;
            width = wantedWidth;
            minimumWidth = wantedWidth;
        } else {
            minimumWidth = wantedWidth;
            width = wantedWidth;
            maximumWidth = wantedWidth;
        }
        if (wantedHeight >= maximumHeight) {
            maximumHeight = wantedHeight;
            height = wantedHeight;
            minimumHeight = wantedHeight;
        } else {
            minimumHeight = wantedHeight;
            height = wantedHeight;
            maximumHeight = wantedHeight;
        }
    }
    visible: true
    color: preview ? UI.Style.lakeNavy : "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: heading.text

    function updateRegion() {
        if (!preview) {
            RunFile.setDialogGeometry(root, Qt.rect(dialog.x, dialog.y, dialog.width, dialog.height), UI.Style.radiusDialog);
        }
    }

    Component.onCompleted: {
        holdSize();
        updateRegion();
    }

    Shortcut {
        sequence: "Escape"
        onActivated: RunFile.close()
    }

    Item {
        id: desktop
        anchors.fill: parent
        visible: root.preview

        Image {
            readonly property real fit: implicitWidth > 0 ? Math.max(parent.width / implicitWidth, parent.height / implicitHeight) : 1
            width: implicitWidth * fit
            height: implicitHeight * fit
            x: (parent.width - width) / 2
            y: (parent.height - height) * 0.45
            source: root.backdrop
        }

        Rectangle {
            anchors.fill: parent
            color: UI.Style.scrim
        }
    }

    Item {
        id: dialogMask
        anchors.fill: parent
        visible: false
        layer.enabled: root.preview

        Rectangle {
            x: dialog.x
            y: dialog.y
            width: dialog.width
            height: dialog.height
            radius: UI.Style.radiusDialog
        }
    }

    MultiEffect {
        visible: root.preview
        anchors.fill: desktop
        source: desktop
        blurEnabled: true
        blur: 1.0
        blurMax: 64
        saturation: 0.4
        autoPaddingEnabled: false
        maskEnabled: true
        maskSource: dialogMask
    }

    UI.BoxShadow {
        x: dialog.x
        y: dialog.y
        width: dialog.width
        height: dialog.height
        radius: UI.Style.radiusDialog
        surfaceColor: UI.Style.shadowMenu
        cutOut: true
        color: UI.Style.shadowMenu
        blur: 1.0
        blurMax: 64
        verticalOffset: 40
    }

    UI.Glass {
        id: dialog

        level: "dialog"
        shadow: false
        x: root.preview ? (root.width - width) / 2 : root.margin
        y: root.preview ? 56 : root.margin - 20
        width: root.dialogWidth
        height: body.y + body.implicitHeight + 24 + footer.height + 2
        border.color: UI.Style.borderDialog
        Accessible.role: Accessible.Dialog
        Accessible.name: root.title
        onHeightChanged: root.updateRegion()

        ColumnLayout {
            id: body
            x: 32
            y: 30
            width: parent.width - 64
            spacing: 22

            RowLayout {
                Layout.fillWidth: true
                spacing: 18

                DragHandler {
                    target: null
                    onActiveChanged: if (active && !root.preview) root.startSystemMove()
                }

                UI.ThemeIcon {
                    Layout.preferredWidth: 60
                    Layout.preferredHeight: 60
                    name: root.terminal ? "application-x-shellscript" : "application-x-executable"
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    UI.Label {
                        id: heading
                        Layout.fillWidth: true
                        size: 22
                        font.weight: UI.Style.weightSemiBold
                        wrapMode: Text.WordWrap
                        text: root.asking ? qsTr("Do you want to run this file?") : qsTr("This file can't run")
                        Accessible.role: Accessible.Heading
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        text: RunFile.fromText
                        size: 13
                        color: UI.Style.inkStatus
                        elide: Text.ElideMiddle
                    }
                }
            }

            UI.Label {
                Layout.fillWidth: true
                visible: root.asking
                text: (RunFile.kind === "installer" ? qsTr("This is a Linux installer that didn't come from the Store, and nothing has checked it.")
                        : RunFile.kind === "script" ? qsTr("This is a script that didn't come from the Store, and nothing has checked it.")
                        : qsTr("This is a Linux program that didn't come from the Store, and nothing has checked it."))
                    + " " + qsTr("Once it runs, it can open, change or delete anything in your account. Only run it if you trust where it came from.")
                size: 14
                lineHeight: 14 * 1.55 * UI.Style.textScale
                lineHeightMode: Text.FixedHeight
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                color: UI.Style.inkStatus
            }

            GridLayout {
                Layout.fillWidth: true
                visible: root.asking
                columns: 2
                columnSpacing: 10
                rowSpacing: 10

                StatusCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    iconName: "exclamation"
                    tone: "warning"
                    title: qsTranslate("Main", "Unknown publisher")
                    description: RunFile.site.length > 0 ? qsTr("Downloaded from %1").arg(RunFile.site) : qsTr("Only run files you trust")
                }

                StatusCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    iconName: root.terminal ? "terminal" : "account"
                    tone: "neutral"
                    title: root.terminal ? qsTr("Opens in Terminal") : qsTr("Runs as you")
                    description: root.terminal ? qsTr("Answer its questions there. A setup window, if it has one, opens on top.")
                        : qsTr("With the same access to your files as you")
                }
            }

            UI.Card {
                Layout.fillWidth: true
                visible: !root.asking
                padding: 17

                contentItem: RowLayout {
                    spacing: 12

                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: 30
                        implicitHeight: 30
                        radius: 15
                        color: Qt.alpha(UI.Style.danger, 0.18)

                        UI.Icon {
                            anchors.centerIn: parent
                            name: "exclamation"
                            size: 15
                            strokeWidth: 2.6
                            color: UI.Style.danger
                        }
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        text: RunFile.message
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }

        Rectangle {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 1
            height: Math.max(76, Math.ceil(footerRow.implicitHeight) + 36)
            bottomLeftRadius: UI.Style.radiusDialog - 1
            bottomRightRadius: UI.Style.radiusDialog - 1
            color: UI.Style.surfaceBand

            Rectangle {
                width: parent.width
                height: 1
                color: UI.Style.borderSubtle
            }

            RowLayout {
                id: footerRow
                anchors.fill: parent
                anchors.leftMargin: 31
                anchors.rightMargin: 31
                spacing: 10

                // One above the other, so long translations leave the
                // buttons room.
                ColumnLayout {
                    Layout.leftMargin: -4
                    spacing: 0
                    visible: root.asking

                    UI.LinkButton {
                        visible: RunFile.canEdit
                        text: qsTr("Edit it instead")
                        onClicked: RunFile.edit()
                    }

                    UI.LinkButton {
                        visible: RunFile.safeBox
                        text: qsTranslate("AppImageWindow", "Run in safe box")
                        onClicked: RunFile.runInSafeBox()
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                UI.Button {
                    visible: root.asking
                    size: "large"
                    kind: "primary"
                    text: qsTr("Run")
                    onClicked: RunFile.run()
                }

                UI.Button {
                    size: "large"
                    text: root.asking ? qsTranslate("Main", "Cancel") : qsTranslate("Main", "Close")
                    onClicked: RunFile.close()
                }
            }
        }
    }
}
