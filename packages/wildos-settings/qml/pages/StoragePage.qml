import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Storage, as Windows 11 lays it out: how full the system drive is and
// what is using it, largest first, each category opening into its own
// view; the other drives below, then the way into Free up space. The
// drive and category views open inside this page and stack in the
// breadcrumb, as Printers does. Measuring (StorageUsage) only runs while
// the page is open.
PageScroll {
    id: page

    property var volumes: System.volumes()
    readonly property var systemVolume: volumes.length > 0 && volumes[0].mount === "/" ? volumes[0] : null
    readonly property var otherVolumes: volumes.filter(v => v !== systemVolume)

    // The drive opened from Storage used on other drives, and the category
    // opened from either drive's list.
    property var drive: null
    property string categoryKey: ""
    readonly property var volume: drive || systemVolume
    readonly property bool onSystemDrive: volume === systemVolume
    readonly property var result: volume ? (StorageUsage.results[volume.mount] || null) : null
    readonly property var category: result && categoryKey.length > 0 ? (result.categories.find(c => c.key === categoryKey) || null) : null

    readonly property int depth: 1 + (drive ? 1 : 0) + (categoryKey.length > 0 ? 1 : 0)
    readonly property var subTitles: (drive ? [drive.name] : []).concat(categoryKey.length > 0 ? [(words[categoryKey] || {}).title || ""] : [])

    function back() {
        if (categoryKey.length > 0) {
            categoryKey = "";
            return true;
        }
        if (drive) {
            drive = null;
            return true;
        }
        return false;
    }

    function measure() {
        // volume itself, not onSystemDrive, which may not have caught up
        // with the change that called this yet.
        if (volume) {
            StorageUsage.scan(volume.mount, volume === systemVolume);
        }
    }

    onVolumeChanged: measure()
    onDepthChanged: contentY = 0
    Component.onCompleted: measure()
    Component.onDestruction: StorageUsage.stop()

    // Each category's title, icon and what it is, and the same for the
    // parts a category is made of ("part:<category>:<part>").
    readonly property var words: ({
        "apps": { title: qsTr("Apps and features"), icon: "apps",
            description: qsTr("Loomra OS and the apps installed with it, Flatpak apps, games and Windows mode") },
        "temp": { title: qsTr("Temporary files"), icon: "trash",
            description: qsTr("Files apps and updates leave behind, and the Recycle Bin") },
        "documents": { title: qsTr("Documents"), icon: "document", description: qsTr("Your Documents folder") },
        "pictures": { title: qsTr("Pictures"), icon: "pictures", description: qsTr("Your Pictures folder") },
        "videos": { title: qsTr("Videos"), icon: "videos", description: qsTr("Your Videos folder") },
        "music": { title: qsTr("Music"), icon: "music", description: qsTr("Your Music folder") },
        "downloads": { title: qsTr("Downloads"), icon: "download", description: qsTr("Your Downloads folder") },
        "desktop": { title: qsTr("Desktop"), icon: "desktop", description: qsTr("Files on your desktop") },
        "people": { title: qsTr("Other people"), icon: "people", description: qsTr("The home folders of other people who use this PC") },
        "system": { title: qsTr("System and reserved"), icon: "system",
            description: qsTr("What Loomra OS needs to run: its settings and data, restore points, the swap file and reserved space") },
        "other": { title: qsTr("Other"), icon: "more", description: qsTr("Files and folders that don't fit the other categories") },
        "part:apps:packages": { title: qsTr("Loomra OS and apps from packages"), icon: "box" },
        "part:apps:flatpak": { title: qsTr("Flatpak apps"), icon: "app", description: qsTr("Apps from the Store and the runtimes they share") },
        "part:apps:games": { title: qsTr("Steam games"), icon: "games", description: qsTr("Games in your Steam libraries on this drive") },
        "part:apps:winmode": { title: qsTr("Windows mode"), icon: "windowsapps", description: qsTr("The disk Windows runs from") },
        "part:system:files": { title: qsTr("System files"), icon: "system", description: qsTr("Loomra OS's settings and data outside your home folder") },
        "part:system:restorePoints": { title: qsTr("Restore points"), icon: "restore", description: qsTr("Copies of the system to go back to"),
            unknown: qsTr("Measuring them needs an administrator, so their space is part of Other.") },
        "part:system:swap": { title: qsTr("Swap file"), icon: "memory", description: qsTr("Room for memory to move to when the RAM is full") },
        "part:system:reserved": { title: qsTr("Reserved space"), icon: "lock",
            description: qsTr("Kept free by the drive so the system can still start when it is full") }
    })

    // The system drive or an opened drive, with its breakdown.
    ColumnLayout {
        Layout.fillWidth: true
        visible: page.categoryKey.length === 0 && page.volume !== null
        spacing: 14

        StorageDriveCard {
            Layout.fillWidth: true
            volume: page.volume || ({ name: "", total: 0, free: 0 })
        }

        StorageCategories {
            Layout.fillWidth: true
            result: page.result
            words: page.words
            onOpened: key => page.categoryKey = key
        }
    }

    StorageCategoryView {
        Layout.fillWidth: true
        visible: page.category !== null
        category: page.category || ({ key: "", bytes: 0, known: true, parts: [] })
        result: page.result || ({ used: 0 })
        words: page.words
        mount: page.volume ? page.volume.mount : ""
        systemDrive: page.onSystemDrive
    }

    // A category whose drive is being measured again (after Remove files)
    // waits here rather than closing.
    UI.Spinner {
        Layout.alignment: Qt.AlignHCenter
        visible: page.categoryKey.length > 0 && page.category === null
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.depth === 1 && page.otherVolumes.length > 0
        spacing: 10

        SectionTitle {
            text: qsTr("Storage used on other drives")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                // USB drives and the like open in Files; measuring one
                // is not worth the wait.
                Repeater {
                    model: page.otherVolumes

                    StorageBarRow {
                        required property var modelData
                        width: parent.width
                        iconName: modelData.removable ? "usb" : "storage"
                        title: modelData.name
                        // On the right rather than as a description: a
                        // wrapped line over the bar sends the row's height
                        // round in a loop.
                        sizeText: qsTr("%1 free of %2").arg(System.formatBytes(modelData.free)).arg(System.formatBytes(modelData.total))
                        share: modelData.total > 0 ? (modelData.total - modelData.free) / modelData.total : 0
                        chevron: !modelData.removable
                        external: modelData.removable && System.hasProgram("wildos-files")
                        onClicked: {
                            if (modelData.removable) {
                                System.launch("wildos-files", [modelData.mount]);
                            } else {
                                page.drive = modelData;
                            }
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.depth === 1
        spacing: 10

        SectionTitle {
            text: qsTr("Free up space")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                // Everything Loomra OS can clear (SettingsFreeSpace.dc), the
                // Recycle Bin included, on a page of its own.
                UI.SettingRow {
                    iconName: "trash"
                    title: qsTr("Clean up")
                    description: qsTr("Recycle Bin, old restore points, update files, app caches and more")
                    chevron: true
                    onClicked: Navigator.open("freespace")
                }

                UI.SettingRow {
                    visible: System.hasProgram("partitionmanager")
                    iconName: "storage"
                    title: qsTr("Disks and volumes")
                    description: qsTr("Format drives and change partitions")
                    external: true
                    onClicked: System.launch("partitionmanager")
                }
            }
        }
    }
}
