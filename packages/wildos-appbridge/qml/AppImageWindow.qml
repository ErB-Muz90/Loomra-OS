import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import WildOS.AppBridge
import WildOS.UI as UI

// Installing an AppImage as a Windows setup does: the app's name and icon,
// Install (or Update), and then it is in Start and in Settings' list of
// apps. The same glass dialog as the Windows app prompt (Main.qml), so the
// words the two share keep Main's translations through qsTranslate.
Window {
    id: root

    property string backdrop
    readonly property bool preview: backdrop.length > 0
    readonly property int margin: 100
    readonly property int dialogWidth: 640
    readonly property string state: AppImageSetup.state
    readonly property bool busy: state === "installing"
    readonly property bool asking: state === "ask" || state === "reading"
    readonly property string name: AppImageSetup.appName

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
            AppImageSetup.setDialogGeometry(root, Qt.rect(dialog.x, dialog.y, dialog.width, dialog.height), UI.Style.radiusDialog);
        }
    }

    Component.onCompleted: {
        holdSize();
        updateRegion();
    }

    Shortcut {
        sequence: "Escape"
        enabled: !root.busy
        onActivated: AppImageSetup.close()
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

                Item {
                    Layout.preferredWidth: 60
                    Layout.preferredHeight: 60

                    Image {
                        anchors.fill: parent
                        visible: AppImageSetup.iconUrl.length > 0
                        source: AppImageSetup.iconUrl
                        sourceSize: Qt.size(120, 120)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                    }

                    UI.ThemeIcon {
                        anchors.fill: parent
                        visible: AppImageSetup.iconUrl.length === 0
                        name: "application-x-executable"
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    UI.Label {
                        id: heading
                        Layout.fillWidth: true
                        size: 22
                        font.weight: UI.Style.weightSemiBold
                        text: root.state === "done" ? qsTranslate("Main", "%1 is ready").arg(root.name)
                            : root.busy ? (AppImageSetup.installed ? qsTr("Updating %1").arg(root.name) : qsTranslate("Main", "Installing %1").arg(root.name))
                            : root.state === "cannot" ? qsTr("This app can't be installed")
                            : root.state === "failed" ? qsTranslate("Main", "Couldn't install %1").arg(root.name)
                            : AppImageSetup.isInstalledCopy ? qsTr("%1 is installed").arg(root.name)
                            : AppImageSetup.sameVersion ? qsTr("%1 is already installed").arg(root.name)
                            : AppImageSetup.installed ? qsTr("Update %1?").arg(root.name)
                            : qsTranslate("Main", "Install %1?").arg(root.name)
                        Accessible.role: Accessible.Heading
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        text: AppImageSetup.fromText
                        size: 13
                        color: UI.Style.inkStatus
                    }
                }
            }

            UI.Label {
                Layout.fillWidth: true
                visible: root.asking
                text: AppImageSetup.isInstalledCopy ? qsTr("This is the installed copy, and it's already in Start.")
                    : AppImageSetup.sameVersion ? qsTr("This version is already installed. Installing it again repairs it.")
                    : AppImageSetup.installed ? (AppImageSetup.installedVersion.length > 0
                        ? qsTr("Version %1 is installed now. Updating replaces it and keeps your settings.").arg(AppImageSetup.installedVersion)
                        : qsTr("An earlier copy is installed now. Updating replaces it and keeps your settings."))
                    : qsTr("This app didn't come from the Store. Installing puts a copy in your Applications folder and adds it to Start, so it opens like any other app.")
                size: 14
                lineHeight: 14 * 1.55 * UI.Style.textScale
                lineHeightMode: Text.FixedHeight
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                color: UI.Style.inkStatus
            }

            GridLayout {
                Layout.fillWidth: true
                visible: root.asking && !AppImageSetup.isInstalledCopy
                columns: 2
                columnSpacing: 10
                rowSpacing: 10

                StatusCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    iconName: "checkmark"
                    tone: "good"
                    title: qsTr("Goes in Start")
                    description: AppImageSetup.version.length > 0 ? qsTr("Version %1").arg(AppImageSetup.version) : qsTr("Uninstall it any time in Settings")
                }

                StatusCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    iconName: "exclamation"
                    tone: "warning"
                    title: qsTranslate("Main", "Unknown publisher")
                    description: qsTranslate("Main", "Only install apps you trust")
                }
            }

            // Copying, then done, or what went wrong.
            UI.Card {
                Layout.fillWidth: true
                visible: !root.asking
                padding: 17

                contentItem: ColumnLayout {
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Rectangle {
                            visible: !root.busy
                            implicitWidth: 30
                            implicitHeight: 30
                            radius: 15
                            color: root.state === "done" ? UI.Style.accentSelected : Qt.alpha(UI.Style.danger, 0.18)

                            UI.Icon {
                                anchors.centerIn: parent
                                name: root.state === "done" ? "checkmark" : "exclamation"
                                size: 15
                                strokeWidth: 2.6
                                color: root.state === "done" ? UI.Style.accentText : UI.Style.danger
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            UI.Label {
                                Layout.fillWidth: true
                                font.weight: UI.Style.weightSemiBold
                                text: root.state === "done" ? qsTranslate("Main", "It's in Start")
                                    : root.busy ? qsTr("Adding it to Start")
                                    : root.state === "cannot" ? qsTranslate("Main", "It can't run on this PC")
                                    : qsTranslate("Main", "That didn't work")
                                wrapMode: Text.WordWrap
                                elide: Text.ElideRight
                                maximumLineCount: 3
                            }

                            UI.Label {
                                Layout.fillWidth: true
                                size: 12
                                color: UI.Style.inkMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideRight
                                maximumLineCount: 4
                                text: root.state === "done" ? qsTr("Uninstall it any time in Settings")
                                    : root.busy ? qsTr("Copying it to your Applications folder")
                                    : AppImageSetup.message
                            }
                        }
                    }

                    UI.ProgressBar {
                        Layout.fillWidth: true
                        visible: root.busy
                        value: AppImageSetup.progress / 100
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

                // Running it without installing, as a setup.exe's "run"
                // would; the safe box when Files offered it.
                // One above the other, so long translations leave the
                // buttons room.
                ColumnLayout {
                    Layout.leftMargin: -4
                    spacing: 0
                    visible: root.asking && !AppImageSetup.isInstalledCopy

                    UI.LinkButton {
                        enabled: root.state === "ask"
                        text: qsTr("Just run it once")
                        onClicked: AppImageSetup.runOnce()
                    }

                    UI.LinkButton {
                        visible: AppImageSetup.safeBox
                        enabled: root.state === "ask"
                        text: qsTr("Run in safe box")
                        onClicked: AppImageSetup.runInSafeBox()
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                UI.Button {
                    visible: !root.busy && root.state !== "cannot"
                    enabled: root.state !== "reading"
                    size: "large"
                    kind: "primary"
                    text: root.state === "done" || (root.asking && AppImageSetup.isInstalledCopy) ? qsTranslate("Main", "Open %1").arg(root.name)
                        : root.state === "failed" ? qsTranslate("Main", "Try again")
                        : AppImageSetup.sameVersion ? qsTr("Reinstall")
                        : AppImageSetup.installed ? qsTr("Update")
                        : qsTranslate("Main", "Install")
                    onClicked: {
                        if (root.state === "done" || AppImageSetup.isInstalledCopy) {
                            AppImageSetup.openApp();
                        } else {
                            AppImageSetup.install();
                        }
                    }
                }

                UI.Button {
                    visible: !root.busy
                    size: "large"
                    text: root.state === "done" ? qsTranslate("Main", "Done") : root.state === "failed" || root.state === "cannot" ? qsTranslate("Main", "Close") : qsTranslate("Main", "Cancel")
                    onClicked: AppImageSetup.close()
                }
            }
        }
    }
}
