import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// One category of Storage opened up, as Windows 11's category pages are:
// its size, what it is made of, and what can be done about it. Your
// folders list their biggest folders and files, Temporary files can be
// removed here (through settings-free-space, the same as Free up space),
// and Apps leads to Installed apps.
ColumnLayout {
    id: view

    required property var category
    required property var result
    property var words: ({})
    // The drive's mount, so Temporary files can measure it again after
    // removing.
    property string mount: ""
    property bool systemDrive: true

    readonly property string key: category ? category.key : ""
    readonly property var word: words[key] || ({})
    readonly property bool folder: ["documents", "pictures", "videos", "music", "downloads", "desktop"].indexOf(key) >= 0
    readonly property real total: category ? category.bytes : 0

    function partOf(name) {
        const parts = category && category.parts ? category.parts : [];
        return parts.find(p => p.key === name) || { bytes: 0, known: true };
    }

    function openInFiles(path) {
        System.launch("wildos-files", [path]);
    }

    spacing: 14

    Notice {
        id: notice
        Layout.fillWidth: true
    }

    // The size, as big as Windows shows it, and what the category is.
    UI.Card {
        Layout.fillWidth: true
        implicitHeight: head.implicitHeight + 36

        RowLayout {
            id: head
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 16

            UI.Icon {
                name: view.word.icon || "folder"
                size: 26
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                UI.Label {
                    Layout.fillWidth: true
                    text: !view.category.known && view.total === 0 ? qsTr("Not counted") : System.formatBytes(view.total)
                    size: 22
                    font.weight: UI.Style.weightSemiBold
                }

                UI.Label {
                    Layout.fillWidth: true
                    text: view.word.description || ""
                    visible: text.length > 0
                    size: 13
                    color: UI.Style.inkMuted
                    wrapMode: Text.Wrap
                }

                UsageBar {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    value: view.result.used > 0 ? view.total / view.result.used : 0
                }

                UI.Label {
                    text: qsTr("%1 of the %2 used on this drive").arg(System.formatBytes(view.total)).arg(System.formatBytes(view.result.used))
                    size: 12
                    color: UI.Style.inkMuted
                }
            }

            UI.Button {
                visible: view.folder
                text: qsTr("Open in Files")
                iconName: "open-folder"
                onClicked: view.openInFiles(view.category.path)
            }
        }
    }

    // Your folders and Other: the biggest things inside.
    ColumnLayout {
        Layout.fillWidth: true
        visible: view.folder || view.key === "other"
        spacing: 10

        SectionTitle {
            text: view.key === "other" ? qsTr("Biggest folders and files that fit no other category") : qsTr("Biggest folders and files")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: view.category.items || []

                    StorageBarRow {
                        required property var modelData
                        width: parent.width
                        iconName: modelData.dir ? "folder" : "document"
                        title: modelData.name
                        bytes: modelData.bytes
                        share: view.total > 0 ? modelData.bytes / view.total : 0
                        external: true
                        onClicked: view.openInFiles(modelData.path)
                    }
                }

                UI.SettingRow {
                    width: parent.width
                    visible: (view.category.items || []).length === 0
                    title: view.folder ? qsTr("This folder is empty") : qsTr("Nothing here could be looked at")
                }

                // Space no walk could reach. Saying where it most likely
                // is beats an unexplained number.
                StorageBarRow {
                    width: parent.width
                    visible: view.key === "other" && view.partOf("rest").bytes > 0
                    iconName: "lock"
                    title: qsTr("Files Loomra OS can't look into")
                    description: view.systemDrive ? qsTr("System files only an administrator can read, restore points and other people's files")
                        : qsTr("Folders only an administrator can read")
                    bytes: view.partOf("rest").bytes
                    share: view.total > 0 ? view.partOf("rest").bytes / view.total : 0
                }
            }
        }
    }

    // Apps and features, Temporary files and System and reserved: what
    // the category is made of.
    UI.Card {
        Layout.fillWidth: true
        visible: ["apps", "system", "people"].indexOf(view.key) >= 0

        Column {
            width: parent.width

            Repeater {
                model: view.key === "temp" ? [] : view.category.parts

                StorageBarRow {
                    required property var modelData
                    readonly property var part: view.words["part:" + view.key + ":" + modelData.key] || ({})
                    width: parent.width
                    iconName: part.icon || (view.key === "people" ? "account" : "folder")
                    title: modelData.name || part.title || modelData.key
                    description: !modelData.known ? (part.unknown || qsTr("Only its owner can open this folder, so it is not counted. Its space is part of Other."))
                        : modelData.count > 0 ? qsTr("%1 packages, Loomra OS itself included").arg(modelData.count)
                        : (part.description || "")
                    bytes: modelData.bytes
                    sizeText: modelData.known ? "" : qsTr("Not counted")
                    share: modelData.known && view.total > 0 ? modelData.bytes / view.total : -1
                }
            }
        }
    }

    // Apps: the way to uninstall, and the biggest of each kind.
    ColumnLayout {
        Layout.fillWidth: true
        visible: view.key === "apps"
        spacing: 10

        UI.Card {
            Layout.fillWidth: true

            UI.SettingRow {
                width: parent.width
                iconName: "apps"
                title: qsTr("Installed apps")
                description: qsTr("Uninstall apps you no longer use")
                chevron: true
                onClicked: Navigator.open("installedapps")
            }
        }

        Repeater {
            model: [
                { title: qsTr("Biggest Flatpak apps"), items: view.category.flatpaks || [], icon: "app" },
                { title: qsTr("Steam games"), items: view.category.games || [], icon: "games" },
                { title: qsTr("Biggest packages"), items: view.category.packages || [], icon: "box" }
            ]

            ColumnLayout {
                id: group
                required property var modelData
                Layout.fillWidth: true
                visible: modelData.items.length > 0
                spacing: 10

                SectionTitle {
                    text: group.modelData.title
                }

                UI.Card {
                    Layout.fillWidth: true

                    Column {
                        width: parent.width

                        Repeater {
                            model: group.modelData.items

                            StorageBarRow {
                                required property var modelData
                                width: parent.width
                                iconName: group.modelData.icon
                                title: modelData.name
                                // A game opens its folder; the others have
                                // nothing to open.
                                external: modelData.path !== undefined
                                bytes: modelData.bytes
                                share: view.total > 0 ? modelData.bytes / view.total : 0
                                onClicked: view.openInFiles(modelData.path)
                            }
                        }
                    }
                }
            }
        }
    }

    // Temporary files: tick and remove, as Windows has it. The sizes are
    // what removing gives back, measured by settings-free-space; files an
    // open app is using are left.
    ColumnLayout {
        id: temp
        Layout.fillWidth: true
        visible: view.key === "temp"
        spacing: 10

        property var ticked: ({ caches: true, updates: true, bin: false })
        readonly property bool measured: !FreeSpace.measuring && Object.keys(FreeSpace.home).length > 0
        function freeable(key) {
            const map = key === "updates" ? FreeSpace.system : FreeSpace.home;
            return map && map[key] ? map[key].bytes : 0;
        }
        // Update files are the system drive's only.
        readonly property var removable: view.systemDrive ? removableAll : removableAll.filter(r => r.key !== "updates")
        readonly property var removableAll: [
            { key: "caches", icon: "refresh", title: qsTr("App caches"), description: qsTr("Files apps keep to start faster. They are made again when needed.") },
            { key: "bin", icon: "trash", title: qsTr("Recycle Bin"), description: qsTr("Files you have deleted. Removing them here is for good.") },
            { key: "updates", icon: "download", title: qsTr("Update files already installed"),
              description: qsTr("Downloaded updates, old kernels and unused Flatpak runtimes. Needs an administrator's password.") }
        ]
        readonly property real chosen: removable.reduce((sum, r) => sum + (ticked[r.key] ? freeable(r.key) : 0), 0)

        onVisibleChanged: {
            if (visible) {
                FreeSpace.measure();
            }
        }
        Component.onCompleted: {
            if (visible) {
                FreeSpace.measure();
            }
        }

        Connections {
            target: FreeSpace
            enabled: temp.visible
            function onCleaned(result) {
                if (result.cancelled) {
                    return;
                }
                const items = result.items || {};
                const freed = Object.keys(items).reduce((sum, k) => sum + (items[k].freed || 0), 0);
                if (freed > 0) {
                    notice.show(qsTr("%1 was removed").arg(System.formatBytes(freed)), "", false);
                } else {
                    notice.show(qsTr("Nothing was removed"), qsTr("Files that open apps are using were left."), true);
                }
                StorageUsage.scan(view.mount, view.systemDrive, true);
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: !temp.measured ? qsTr("Measuring what can be removed")
                    : qsTr("%1 can be removed").arg(System.formatBytes(temp.chosen))
                wrapMode: Text.Wrap
            }

            UI.Button {
                kind: "primary"
                text: FreeSpace.cleaning ? qsTr("Removing files") : qsTr("Remove files")
                busy: FreeSpace.measuring || FreeSpace.cleaning
                enabled: temp.measured && !FreeSpace.cleaning && temp.chosen > 0
                onClicked: removeDialog.open()
            }
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: temp.removable

                    StorageBarRow {
                        id: removeRow
                        required property var modelData
                        width: parent.width
                        title: modelData.title
                        description: modelData.description
                        bytes: temp.measured ? temp.freeable(modelData.key) : view.partOf(modelData.key).bytes
                        leading: [
                            UI.CheckBox {
                                anchors.verticalCenter: parent.verticalCenter
                                checked: temp.ticked[removeRow.modelData.key] === true
                                enabled: temp.measured && !FreeSpace.cleaning
                                Accessible.name: removeRow.title
                                onToggled: {
                                    const t = Object.assign({}, temp.ticked);
                                    t[removeRow.modelData.key] = checked;
                                    temp.ticked = t;
                                    checked = Qt.binding(() => temp.ticked[removeRow.modelData.key] === true);
                                }
                            },
                            UI.Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: removeRow.modelData.icon
                                size: 19
                            }
                        ]
                    }
                }
            }
        }

        SectionTitle {
            text: qsTr("Looked after automatically")
        }

        // Nothing to tick: Loomra OS keeps these in check on its own.
        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                StorageBarRow {
                    width: parent.width
                    iconName: "clock"
                    title: qsTr("Temporary folders")
                    description: qsTr("Emptied when you restart, or after 30 days")
                    bytes: view.partOf("tmp").bytes
                    visible: view.systemDrive
                }

                StorageBarRow {
                    width: parent.width
                    iconName: "list"
                    title: qsTr("System logs")
                    description: qsTr("Kept under a size limit, the oldest removed first")
                    bytes: view.partOf("logs").bytes
                    visible: view.systemDrive
                }

                UI.SettingRow {
                    width: parent.width
                    iconName: "storage"
                    title: qsTr("More ways to free up space")
                    description: qsTr("Old restore points, leftovers from removed apps and large downloads")
                    chevron: true
                    onClicked: Navigator.open("freespace")
                }
            }
        }

        UI.Dialog {
            id: removeDialog
            title: qsTr("Remove %1?").arg(System.formatBytes(temp.chosen))
            text: qsTr("These files are removed for good. Your documents, pictures and settings are not touched.")
            buttons: [
                UI.Button {
                    text: qsTr("Remove files")
                    kind: "primary"
                    onClicked: {
                        removeDialog.close();
                        FreeSpace.clean(temp.removable.filter(r => temp.ticked[r.key]).map(r => r.key), []);
                    }
                },
                UI.Button {
                    text: qsTr("Cancel")
                    onClicked: removeDialog.close()
                }
            ]
        }
    }

    // Other people: their folders are theirs, so the page says what it did
    // and did not count.
    UI.Card {
        Layout.fillWidth: true
        visible: view.key === "people"

        UI.SettingRow {
            width: parent.width
            iconName: "people"
            title: qsTr("Other users")
            description: qsTr("Add or remove people who use this PC")
            chevron: true
            onClicked: Navigator.open("otherusers")
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: view.key === "system"

        UI.SettingRow {
            width: parent.width
            iconName: "storage"
            title: qsTr("Free up space")
            description: qsTr("Old restore points and update files can be cleared")
            chevron: true
            onClicked: Navigator.open("freespace")
        }
    }
}
