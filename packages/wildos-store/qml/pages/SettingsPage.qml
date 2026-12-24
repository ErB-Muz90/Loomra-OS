import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Store
import WildOS.UI as UI

// The Store's Settings: where apps come from. Flathub and any Flatpak
// source added here can be switched off or removed; Loomra OS's own
// repositories and Debian's are shown for what they are and left alone.
// Adding a source reads its .flatpakrepo first and says what it is and
// what trusting it means before anything is added.
PageFlick {
    id: page

    property var store
    property string arg
    property string kind

    readonly property var sources: Sources.list
    readonly property bool betaAdded: sources.some(s => s.address === "dl.flathub.org/beta-repo")
    readonly property string betaAddress: "https://flathub.org/beta-repo/flathub-beta.flatpakrepo"
    // Set while the add confirmation is the one asking, so a file that
    // fails to read says so under the field instead.
    property bool asking: false
    property string added
    property var removing: null

    // From Main.qml, for a .flatpakrepo opened from Files or a web page.
    function addFrom(address) {
        addressField.text = address.startsWith("/") || address.startsWith("file:") ? "" : address.replace(/^flatpak\+/, "");
        page.added = "";
        page.asking = true;
        Sources.look(address);
    }

    function countText(n) {
        return n === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(n);
    }

    Component.onCompleted: Sources.refresh()
    Component.onDestruction: Sources.clearPreview()

    Connections {
        target: Sources
        function onPreviewChanged() {
            const state = Sources.previewState;
            if (state === "ready" && page.asking) {
                addDialog.open();
            } else if (state === "added") {
                page.added = Sources.preview.title || "";
                addressField.text = "";
                addDialog.close();
                Sources.clearPreview();
            } else if (state === "problem" && !addDialog.opened) {
                page.asking = false;
            }
        }
    }

    PageTitle {
        title: qsTr("Settings")
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 14

        SectionHeader {
            title: qsTr("Sources")
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            text: qsTr("Where the Store gets apps from. An app that's in more than one source installs from Flathub unless you pick another on its page.")
            size: 13.5
            lineHeight: 1.45
            color: Metrics.inkSecondary
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: sourceList.implicitHeight
            radius: Metrics.radiusCard
            color: Metrics.card

            Column {
                id: sourceList
                width: parent.width

                Repeater {
                    model: page.sources

                    Item {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool system: modelData.kind === "system"
                        readonly property bool working: Sources.busyName === modelData.name
                        width: sourceList.width
                        implicitHeight: Math.max(76, rowText.implicitHeight + 32)

                        Rectangle {
                            visible: row.index > 0
                            x: 20
                            width: parent.width - 40
                            height: 1
                            color: Metrics.divider
                        }

                        Rectangle {
                            id: tile
                            x: 20
                            anchors.verticalCenter: parent.verticalCenter
                            width: 40
                            height: 40
                            radius: 10
                            color: Metrics.iconWell

                            WildOSMark {
                                visible: row.modelData.name === "@wildos"
                                anchors.centerIn: parent
                                size: 20
                            }

                            StoreIcon {
                                visible: row.modelData.name !== "@wildos"
                                anchors.centerIn: parent
                                name: row.system ? "box" : row.modelData.locked ? "store" : "globe"
                                size: 20
                                color: row.modelData.enabled ? UI.Style.accent : Metrics.inkTertiary
                            }
                        }

                        Column {
                            id: rowText
                            anchors.left: tile.right
                            anchors.leftMargin: 16
                            anchors.right: controls.left
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3

                            Row {
                                spacing: 8

                                UI.Label {
                                    text: row.modelData.title
                                    size: 14.5
                                    font.weight: UI.Style.weightSemiBold
                                    color: row.modelData.enabled ? UI.Style.ink : Metrics.inkSecondary
                                }

                                UI.Label {
                                    anchors.baseline: parent.children[0].baseline
                                    text: row.modelData.address
                                    size: 12.5
                                    color: Metrics.inkTertiary
                                }
                            }

                            UI.Label {
                                width: parent.width
                                visible: text.length > 0
                                text: row.modelData.comment || ""
                                size: 12.5
                                color: Metrics.inkSecondary
                                wrapMode: Text.Wrap
                                elide: Text.ElideNone
                                maximumLineCount: 2
                            }

                            UI.Label {
                                width: parent.width
                                text: {
                                    const s = row.modelData;
                                    if (row.working) {
                                        return qsTr("Working on it");
                                    }
                                    if (!s.enabled) {
                                        return s.installed > 0 ? qsTr("Off. Apps installed from here don't get updates.") : qsTr("Off");
                                    }
                                    if (s.apps < 0) {
                                        return "";
                                    }
                                    const parts = [page.countText(s.apps)];
                                    // Only worth saying when another source
                                    // has some of the same apps.
                                    if (s.only >= 0 && s.only < s.apps && page.sources.filter(x => x.kind === "flatpak").length > 1) {
                                        parts.push(qsTr("%1 only from here").arg(s.only));
                                    }
                                    if (s.installed > 0) {
                                        parts.push(qsTr("%1 installed").arg(s.installed));
                                    }
                                    return parts.join(", ");
                                }
                                visible: text.length > 0
                                size: 12.5
                                color: Metrics.inkTertiary
                                font.features: { "tnum": 1 }
                            }
                        }

                        Row {
                            id: controls
                            anchors.right: parent.right
                            anchors.rightMargin: 20
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 14

                            UI.Label {
                                visible: row.system
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Managed by Loomra OS")
                                size: 12.5
                                color: Metrics.inkTertiary
                            }

                            UI.Spinner {
                                visible: row.working
                                anchors.verticalCenter: parent.verticalCenter
                                size: 18
                            }

                            StoreLink {
                                visible: row.modelData.removable
                                anchors.verticalCenter: parent.verticalCenter
                                enabled: Sources.busyName.length === 0
                                text: qsTr("Remove")
                                Accessible.name: qsTr("Remove %1").arg(row.modelData.title)
                                onClicked: {
                                    page.removing = row.modelData;
                                    removeDialog.open();
                                }
                            }

                            UI.Toggle {
                                visible: !row.system
                                anchors.verticalCenter: parent.verticalCenter
                                checked: row.modelData.enabled
                                enabled: Sources.busyName.length === 0 || row.working
                                locked: row.modelData.locked
                                lockedReason: qsTr("The Store's own apps come from Flathub, so it stays on")
                                Accessible.name: row.modelData.title
                                onToggled: Sources.setEnabled(row.modelData.name, checked)
                            }
                        }
                    }
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: Sources.message.length > 0
            text: Sources.message
            size: 13
            color: Metrics.danger
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 14

        SectionHeader {
            title: qsTr("Add a source")
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            text: qsTr("Some apps, and test versions of others, come from places other than Flathub. Paste the address of the source's .flatpakrepo file, or open one you've downloaded.")
            size: 13.5
            lineHeight: 1.45
            color: Metrics.inkSecondary
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            spacing: 10

            UI.TextField {
                id: addressField
                Layout.fillWidth: true
                placeholderText: "https://example.org/apps.flatpakrepo"
                accessibleName: qsTr("Address of the source")
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                onAccepted: addButton.clicked()
            }

            UI.Button {
                id: addButton
                kind: "primary"
                text: qsTr("Add")
                enabled: addressField.text.trim().length > 0 && Sources.previewState !== "reading"
                busy: Sources.previewState === "reading" && addressField.text.trim().length > 0
                onClicked: page.addFrom(addressField.text.trim())
            }

            UI.Button {
                text: qsTr("Open a file")
                iconName: "open-folder"
                onClicked: fileDialog.open()
            }
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            visible: text.length > 0
            text: Sources.previewState === "problem" && !addDialog.opened ? Sources.preview.problem
                : page.added.length > 0 ? qsTr("%1 was added. Its apps are in the Store now.").arg(page.added) : ""
            size: 13
            color: Sources.previewState === "problem" ? Metrics.danger : Metrics.success
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Column {
            Layout.fillWidth: true
            visible: !page.betaAdded
            spacing: 8

            UI.Label {
                text: qsTr("Suggested")
                size: 13
                font.weight: UI.Style.weightSemiBold
            }

            Rectangle {
                width: Math.min(parent.width, 760)
                height: betaRow.implicitHeight + 28
                radius: Metrics.radiusCard
                color: Metrics.card

                RowLayout {
                    id: betaRow
                    x: 20
                    width: parent.width - 40
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 16

                    Column {
                        Layout.fillWidth: true
                        spacing: 3

                        UI.Label {
                            text: "Flathub Beta"
                            size: 14.5
                            font.weight: UI.Style.weightSemiBold
                        }

                        UI.Label {
                            width: parent.width
                            text: qsTr("Test versions of apps before they reach Flathub. Newer, and more likely to have problems.")
                            size: 12.5
                            color: Metrics.inkSecondary
                            wrapMode: Text.Wrap
                            elide: Text.ElideNone
                        }
                    }

                    PillButton {
                        text: qsTr("Add")
                        enabled: Sources.previewState !== "reading" && Sources.previewState !== "adding"
                        Accessible.name: qsTr("Add Flathub Beta")
                        onClicked: page.addFrom(page.betaAddress)
                    }
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 760
            text: qsTr("Package repositories, such as PPAs, can't be added here. They can stop Loomra OS from updating.")
            size: 12.5
            lineHeight: 1.45
            color: Metrics.inkTertiary
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Open a source")
        nameFilters: [qsTr("Flatpak sources (*.flatpakrepo)"), qsTr("All files (*)")]
        onAccepted: page.addFrom(selectedFile.toString())
    }

    UI.Dialog {
        id: addDialog
        readonly property var info: Sources.preview
        readonly property bool adding: Sources.previewState === "adding"
        severity: "warning"
        keepInHistory: false
        title: qsTr("Add %1 as a source?").arg(info.title || "")
        text: info.comment || ""
        closePolicy: adding ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
        onClosed: {
            page.asking = false;
            if (Sources.previewState !== "added") {
                Sources.clearPreview();
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            UI.Label {
                Layout.fillWidth: true
                visible: text.length > 0 && text !== (addDialog.info.comment || "")
                text: addDialog.info.description || ""
                size: 13
                lineHeight: 1.45
                color: Metrics.inkSecondary
                wrapMode: Text.Wrap
                elide: Text.ElideNone
                maximumLineCount: 4
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 14
                rowSpacing: 6

                UI.Label {
                    text: qsTr("Address")
                    size: 13
                    color: Metrics.inkTertiary
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: addDialog.info.url || ""
                    size: 13
                    elide: Text.ElideMiddle
                }

                UI.Label {
                    visible: (addDialog.info.homepage || "").length > 0
                    text: qsTr("Website")
                    size: 13
                    color: Metrics.inkTertiary
                }

                StoreLink {
                    visible: (addDialog.info.homepage || "").length > 0
                    Layout.leftMargin: -4
                    text: (addDialog.info.homepage || "").replace(/^https?:\/\//, "").replace(/\/$/, "")
                    onClicked: Qt.openUrlExternally(addDialog.info.homepage)
                }
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Its signing key will be trusted, so apps from it install without asking again.")
                size: 13
                lineHeight: 1.45
                color: Metrics.inkSecondary
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: warning.implicitHeight + 24
                radius: UI.Style.radiusMd
                color: UI.Style.warningSoft
                border.width: 1
                border.color: Qt.alpha(UI.Style.warning, 0.35)

                Row {
                    x: 14
                    width: parent.width - 28
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    UI.Icon {
                        name: "warning"
                        size: 16
                        color: UI.Style.warning
                    }

                    UI.Label {
                        id: warning
                        width: parent.width - 26
                        text: qsTr("Apps from here aren't checked by Loomra OS. Only add sources you trust.")
                        size: 13
                        font.weight: UI.Style.weightSemiBold
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                    }
                }
            }

            UI.Label {
                Layout.fillWidth: true
                visible: Sources.previewState === "problem"
                text: Sources.preview.problem || ""
                size: 13
                color: Metrics.danger
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }
        }

        buttons: [
            UI.Button {
                kind: "primary"
                text: qsTr("Add source")
                busy: addDialog.adding
                enabled: Sources.previewState === "ready" || addDialog.adding
                onClicked: Sources.add()
            },
            UI.Button {
                text: qsTr("Cancel")
                enabled: !addDialog.adding
                onClicked: addDialog.close()
            }
        ]
    }

    UI.Dialog {
        id: removeDialog
        readonly property int apps: page.removing ? page.removing.installed : 0
        title: page.removing ? qsTr("Remove %1?").arg(page.removing.title) : ""
        text: !page.removing ? ""
            : apps === 1 ? qsTr("The app you installed from %1 stays on this PC, but it stops getting updates. You can uninstall it as well.").arg(page.removing.title)
            : apps > 1 ? qsTr("The %1 apps you installed from %2 stay on this PC, but they stop getting updates. You can uninstall them as well.").arg(apps).arg(page.removing.title)
            : qsTr("Its apps leave the Store. You can add it again at any time.")

        buttons: [
            UI.Button {
                kind: "primary"
                danger: true
                text: removeDialog.apps > 0 ? qsTr("Remove and keep apps") : qsTr("Remove")
                onClicked: {
                    removeDialog.close();
                    Sources.remove(page.removing.name, false);
                }
            },
            UI.Button {
                visible: removeDialog.apps > 0
                danger: true
                text: removeDialog.apps === 1 ? qsTr("Remove and uninstall the app") : qsTr("Remove and uninstall apps")
                onClicked: {
                    removeDialog.close();
                    Sources.remove(page.removing.name, true);
                }
            },
            UI.Button {
                text: qsTr("Cancel")
                onClicked: removeDialog.close()
            }
        ]
    }
}
