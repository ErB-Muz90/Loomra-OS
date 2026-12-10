import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// System > Backup and Rewind: Rewind keeps earlier versions of your files
// on this PC, the Backup app keeps them on your drive, and Files shows both
// as one timeline. This page sets how often and how much Rewind keeps, says
// when Backup last ran, and how far back each reaches.
PageScroll {
    id: page

    readonly property bool canKeep: BackupRewind.installed && BackupRewind.supported

    // "3 weeks back", from the oldest version kept.
    function reach(oldest) {
        if (!Format.isValid(oldest)) {
            return "";
        }
        const days = Math.floor((Date.now() - oldest.getTime()) / 86400000);
        if (days < 1) {
            return qsTr("Today only");
        }
        if (days < 14) {
            return days === 1 ? qsTr("1 day back") : qsTr("%1 days back").arg(days);
        }
        if (days < 61) {
            return qsTr("%1 weeks back").arg(Math.floor(days / 7));
        }
        if (days < 730) {
            return qsTr("%1 months back").arg(Math.floor(days / 30));
        }
        return qsTr("%1 years back").arg(Math.floor(days / 365));
    }

    function backupText() {
        if (!BackupRewind.backupInstalled) {
            return qsTr("Install Backup from the Store to keep copies on another drive");
        }
        if (BackupRewind.driveState === "notSetUp") {
            return qsTr("Not set up yet");
        }
        if (Format.isValid(BackupRewind.lastBackup)) {
            return qsTr("Last backed up %1").arg(Format.dayAndTime(BackupRewind.lastBackup));
        }
        return qsTr("No backup yet");
    }

    function save(on, interval, gb) {
        BackupRewind.set(on, interval, gb);
    }

    Component.onCompleted: BackupRewind.refresh()

    Notice {
        id: notice
        Layout.fillWidth: true
    }

    Connections {
        target: BackupRewind
        function onBusyChanged() {
            if (!BackupRewind.busy && BackupRewind.error.length > 0) {
                notice.show(qsTr("Nothing was changed"), BackupRewind.error, true);
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                width: parent.width
                iconName: "undo"
                title: qsTr("Rewind")
                description: page.canKeep ? qsTr("Keeps earlier versions of your files on this PC")
                    : qsTr("This PC's disk can't keep versions, so Rewind uses your backups only")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: page.canKeep
                    enabled: !BackupRewind.busy
                    checked: BackupRewind.enabled
                    Accessible.name: qsTr("Rewind")
                    onToggled: page.save(checked, BackupRewind.interval, BackupRewind.spaceGb)
                }
            }

            UI.SettingRow {
                width: parent.width
                visible: page.canKeep
                enabled: BackupRewind.enabled && !BackupRewind.busy
                iconName: "clock"
                title: qsTr("Save a version")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Save a version")
                    model: [
                        { value: "hour", text: qsTr("Every hour") },
                        { value: "15min", text: qsTr("Every 15 minutes") },
                        { value: "day", text: qsTr("Once a day") }
                    ]
                    currentIndex: model.findIndex(o => o.value === BackupRewind.interval)
                    onActivated: index => page.save(BackupRewind.enabled, model[index].value, BackupRewind.spaceGb)
                }
            }

            UI.SettingRow {
                width: parent.width
                visible: page.canKeep
                enabled: !BackupRewind.busy
                iconName: "storage"
                title: qsTr("Space for earlier versions")
                description: qsTr("The oldest go first when it fills up")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Space for earlier versions")
                    model: [20, 50, 100].map(gb => ({ value: gb, text: qsTr("Up to %1 GB").arg(gb) }))
                    currentIndex: model.findIndex(o => o.value === BackupRewind.spaceGb)
                    onActivated: index => page.save(BackupRewind.enabled, BackupRewind.interval, model[index].value)
                }
            }

            UI.SettingRow {
                width: parent.width
                iconName: "usb"
                title: qsTr("Backup drive")
                description: page.backupText()

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: BackupRewind.backupInstalled
                    text: qsTr("Open Backup")
                    onClicked: BackupRewind.openBackup()
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10

        SectionTitle {
            text: qsTr("How far back you can go")
        }

        UI.Card {
            Layout.fillWidth: true

            ColumnLayout {
                width: parent.width
                spacing: 0

                ReachRow {
                    Layout.fillWidth: true
                    visible: page.canKeep
                    title: qsTr("On this PC")
                    value: BackupRewind.spaceGb > 0 ? BackupRewind.usedBytes / (BackupRewind.spaceGb * 1073741824) : 0
                    detail: BackupRewind.pcCount > 0 ? qsTr("%1 of %2 GB").arg(System.formatBytes(BackupRewind.usedBytes)).arg(BackupRewind.spaceGb)
                        : BackupRewind.enabled ? qsTr("The first version is saved within the hour") : qsTr("Rewind is off")
                    reachText: page.reach(BackupRewind.pcOldest)
                }

                ReachRow {
                    Layout.fillWidth: true
                    title: qsTr("On the drive")
                    value: Math.max(0, BackupRewind.driveFull)
                    detail: BackupRewind.driveState === "noDrive" ? qsTr("%1 isn't plugged in, so this is as it was last seen").arg(BackupRewind.driveName.length > 0 ? BackupRewind.driveName : qsTr("The drive"))
                        : BackupRewind.driveState === "notSetUp" || !BackupRewind.backupInstalled ? qsTr("No backup drive")
                        : BackupRewind.driveFull >= 0 ? qsTr("%1% of the drive used").arg(Math.round(BackupRewind.driveFull * 100)) : ""
                    reachText: BackupRewind.driveCount > 0 ? page.reach(BackupRewind.driveOldest) : qsTr("No backups yet")
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("In Files, right-click a file and choose Rewind, or choose Rewind on the command bar to see a folder as it was.")
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
        }
    }

    component ReachRow: Item {
        id: reachRow
        property string title
        property real value
        property string detail
        property string reachText
        implicitHeight: reachColumn.implicitHeight + 28

        ColumnLayout {
            id: reachColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            spacing: 6

            RowLayout {
                Layout.fillWidth: true

                UI.Label {
                    Layout.fillWidth: true
                    text: reachRow.title
                    font.weight: UI.Style.weightSemiBold
                }

                UI.Label {
                    text: reachRow.reachText
                    color: UI.Style.accentText
                }
            }

            UsageBar {
                Layout.fillWidth: true
                value: reachRow.value
            }

            UI.Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: reachRow.detail
                size: 12
                color: UI.Style.inkMuted
                wrapMode: Text.Wrap
            }
        }
    }
}
