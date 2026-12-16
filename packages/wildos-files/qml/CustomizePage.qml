pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI

// Properties > Customise for a folder, laid out as Windows has it: what
// the folder is optimised for, its picture and its icon. Kept on OK.
ColumnLayout {
    id: page

    property url url
    property bool picking: false
    readonly property var kinds: [
        { value: "general", text: qsTr("General items") },
        { value: "documents", text: qsTr("Documents") },
        { value: "pictures", text: qsTr("Pictures") },
        { value: "music", text: qsTr("Music") },
        { value: "videos", text: qsTr("Videos") }
    ]

    spacing: 12

    function commit() {
        look.apply();
    }

    FolderLook {
        id: look
        url: page.url
        onFailed: message => problem.text = message
    }

    component Heading: UI.Label {
        Layout.topMargin: 6
        font.weight: UI.Style.weightSemiBold
    }

    component Note: UI.Label {
        Layout.fillWidth: true
        size: 12
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    Heading {
        Layout.topMargin: 0
        text: qsTr("What kind of folder do you want?")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12

        UI.Label {
            text: qsTr("Optimise this folder for")
        }
        UI.ComboBox {
            Layout.fillWidth: true
            accessibleName: qsTr("Optimise this folder for")
            model: page.kinds
            currentIndex: page.kinds.findIndex(k => k.value === look.kind)
            onActivated: look.kind = currentValue
        }
    }

    UI.CheckBox {
        text: qsTr("Also apply this template to all subfolders")
        checked: look.subfolders
        onToggled: look.subfolders = checked
    }

    Note {
        text: look.kind === "pictures" || look.kind === "videos"
            ? qsTr("Opens with the view chosen for photo and video folders, large icons unless another was applied to all of them.")
            : qsTr("Opens with the view chosen for everyday folders, medium icons unless another was applied to all of them.")
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: 1
        color: Metrics.rule
    }

    Heading {
        text: qsTr("Folder pictures")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            Note {
                text: qsTr("Choose a picture to show on this folder's icon in large icon views.")
            }
            RowLayout {
                spacing: 8

                UI.Button {
                    text: qsTr("Choose file…")
                    onClicked: {
                        problem.text = "";
                        look.choosePicture();
                    }
                }
                UI.Button {
                    text: qsTr("Restore default")
                    enabled: look.picture.toString().length > 0
                    onClicked: look.restorePicture()
                }
            }
        }

        Item {
            implicitWidth: 72
            implicitHeight: 72

            FileIcon {
                anchors.fill: parent
                size: 72
                iconName: (look.icon.length > 0 ? look.icon + "," : "") + "folder"
                visible: look.picture.toString().length === 0
            }
            Image {
                anchors.fill: parent
                anchors.margins: 6
                visible: look.picture.toString().length > 0
                source: look.picture
                sourceSize: Qt.size(144, 144)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: 1
        color: Metrics.rule
    }

    Heading {
        text: qsTr("Folder icons")
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            Note {
                text: qsTr("Change the icon the folder shows in every view. Other apps that follow KDE's folder settings show it too.")
            }
            RowLayout {
                spacing: 8

                UI.Button {
                    text: qsTr("Change icon…")
                    onClicked: page.picking = !page.picking
                }
                UI.Button {
                    text: qsTr("Restore defaults")
                    enabled: look.icon.length > 0
                    onClicked: look.restoreIcon()
                }
            }
        }

        FileIcon {
            size: 48
            iconName: (look.icon.length > 0 ? look.icon + "," : "") + "folder"
        }
    }

    // The icon picker: the theme's folder icons, or a picture of one's own.
    ColumnLayout {
        visible: page.picking
        Layout.fillWidth: true
        spacing: 8

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 200
            radius: UI.Style.radiusSm
            color: UI.Style.surfaceSunken
            border.width: 1
            border.color: UI.Style.borderField

            GridView {
                id: grid
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                cellWidth: 52
                cellHeight: 52
                boundsBehavior: Flickable.StopAtBounds
                model: page.picking ? look.themeIcons() : []
                ScrollBar.vertical: UI.ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Icons")

                delegate: T.AbstractButton {
                    id: choice

                    required property string modelData

                    width: 48
                    height: 48
                    hoverEnabled: true
                    Accessible.name: modelData
                    onClicked: look.setIcon(modelData)

                    background: Rectangle {
                        radius: UI.Style.radiusSm
                        color: look.icon === choice.modelData ? UI.Style.accentSelected : choice.hovered ? UI.Style.surfaceHover : "transparent"
                        border.width: look.icon === choice.modelData ? 1 : 0
                        border.color: UI.Style.accentBorderStrong
                    }

                    contentItem: Item {
                        FileIcon {
                            anchors.centerIn: parent
                            size: 32
                            iconName: choice.modelData
                        }
                    }

                    UI.Tooltip {
                        visible: choice.hovered
                        text: choice.modelData
                    }
                }
            }
        }

        RowLayout {
            spacing: 8

            Item { Layout.fillWidth: true }

            UI.Button {
                text: qsTr("Browse…")
                onClicked: {
                    problem.text = "";
                    look.browseIcon();
                }
            }
        }
    }

    UI.Label {
        id: problem
        visible: text.length > 0
        Layout.fillWidth: true
        size: 12
        color: UI.Style.danger
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
}
