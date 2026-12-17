import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// Display > Graphics driver, shown on PCs with an NVIDIA card: the open
// driver Wild OS ships, NVIDIA's driver as Debian builds it, or NVIDIA's as
// NVIDIA builds it in a series of the person's choosing (Graphics,
// settings-graphics-driver). Everything happens here; with Secure Boot on,
// the one step outside Wild OS is typing a code into the firmware's own blue
// screen at the next restart, so the page shows that code and what to press.
PageScroll {
    id: page

    // What the cards show as chosen: what is installed, until a card is picked.
    // "open", "nvidia" (Debian's build) or "nvidia-own" (NVIDIA's).
    readonly property string installed: Graphics.nvidiaBuild === "nvidia" ? "nvidia-own"
        : Graphics.nvidiaBuild === "debian" ? "nvidia" : "open"
    // With no NVIDIA driver yet, a card that can use NVIDIA's build starts on
    // it: Debian's 550 has no explicit sync, so Xwayland games flicker on it.
    // Not after the trial put the open driver back.
    property string choice: page.installed === "open" && Graphics.canUseNvidiaBuild
        && !Graphics.trialFailed && Graphics.nvidiaSeriesList.length > 0 ? "nvidia-own" : page.installed
    // The series of NVIDIA's own build picked: the one installed, else the newest.
    property string series: Graphics.nvidiaSeries.length > 0 ? Graphics.nvidiaSeries : Graphics.nvidiaSeriesList[0]
    readonly property bool changing: page.choice !== page.installed
        || (page.choice === "nvidia-own" && page.series !== Graphics.nvidiaSeries)

    component DebianCard: UI.ChoiceCard {
        Layout.fillWidth: true
        title: qsTr("NVIDIA's driver, built by Debian")
        // 550 lacks the explicit sync Xwayland needs (555 and newer), so
        // Minecraft Java and other X11 games flicker or crash in full screen.
        // Where that is the only choice, VSync on hides most of it.
        description: Graphics.canUseNvidiaBuild
            ? qsTr("Made by NVIDIA, closed source, version 550 as Debian ships it. Supports cards up to the RTX 40 series. NVIDIA's build is better on this card: with 550, games that run through Xwayland, like Minecraft Java Edition, can flicker or crash in full screen.")
            : qsTr("Much faster in games and 3D. Made by NVIDIA, closed source, version 550 as Debian ships it. Supports GeForce GTX 900 series cards up to RTX 40 series. If a game flickers, turning on VSync in its settings usually helps.")
        showIndicator: true
        checkable: false
        checked: page.choice === "nvidia"
        enabled: !Graphics.busy
        onClicked: page.choice = "nvidia"
    }

    Notice {
        id: notice
        Layout.fillWidth: true
    }

    Connections {
        target: Graphics
        function onChanged() {
            if (!Graphics.busy && Graphics.error.length > 0) {
                notice.show(qsTr("The driver was not changed"), Graphics.error, true);
                page.choice = page.installed;
                page.series = Graphics.nvidiaSeries.length > 0 ? Graphics.nvidiaSeries : Graphics.nvidiaSeriesList[0];
            }
        }
    }

    // The first start-up with NVIDIA's driver never showed a desktop, and
    // graphics-driver-trial went back to the open driver.
    UI.Card {
        Layout.fillWidth: true
        visible: Graphics.trialFailed && !Graphics.nvidiaInstalled && !Graphics.busy
        tinted: true
        padding: 18

        ColumnLayout {
            width: parent.width
            spacing: 8

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("NVIDIA's driver did not start on this PC")
                font.weight: UI.Style.weightSemiBold
                wrapMode: Text.WordWrap
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("The desktop never appeared with it, so Wild OS put the open driver back. What the PC was doing at the time is saved in /var/log/wildos/graphics-driver.")
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "chip"
                title: Graphics.nvidiaName
                description: Graphics.driverInUse === "nvidia" && Graphics.nvidiaVersion.length > 0
                    ? (Graphics.nvidiaBuild === "nvidia" ? qsTr("Using NVIDIA's driver %1, built by NVIDIA").arg(Graphics.nvidiaVersion)
                       : qsTr("Using NVIDIA's driver %1, built by Debian").arg(Graphics.nvidiaVersion))
                    : Graphics.driverInUse === "nvidia" ? qsTr("Using NVIDIA's driver")
                    : Graphics.driverInUse === "nouveau" ? qsTr("Using the open driver")
                    : qsTr("No driver is using it yet")
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 10

        SectionTitle {
            text: qsTr("Driver")
        }

        UI.ChoiceCard {
            Layout.fillWidth: true
            title: qsTr("Open driver (built in)")
            description: qsTr("Comes with Wild OS and works on every NVIDIA card. Fine for everyday use, slower in games and 3D.")
            showIndicator: true
            checkable: false
            checked: page.choice === "open"
            enabled: !Graphics.busy
            onClicked: page.choice = "open"
        }

        // Cards that can use NVIDIA's build get it first and recommended;
        // older ones keep Debian's 550 as their choice, NVIDIA's greyed out
        // below it.
        DebianCard {
            visible: Graphics.canUseNvidiaBuild
        }

        UI.ChoiceCard {
            Layout.fillWidth: true
            title: qsTr("NVIDIA's driver, built by NVIDIA")
            note: Graphics.canUseNvidiaBuild ? qsTr("Recommended") : ""
            description: Graphics.canUseNvidiaBuild
                ? qsTr("NVIDIA's newest drivers, straight from NVIDIA, with HDR and variable refresh rate on the desktop. Choose the version below; updates within it come with Wild OS's.")
                : qsTr("Needs a GeForce GTX 16 or RTX 20 series card or newer, so this card can't use it.")
            showIndicator: true
            checkable: false
            checked: page.choice === "nvidia-own"
            enabled: !Graphics.busy && Graphics.canUseNvidiaBuild
            onClicked: page.choice = "nvidia-own"
        }

        UI.Card {
            Layout.fillWidth: true
            visible: page.choice === "nvidia-own"

            Column {
                width: parent.width

                UI.SettingRow {
                    id: versionRow
                    iconName: "chip"
                    title: qsTr("Version")
                    description: qsTr("The newest is best for recent games and cards. An older one is there if a game or app misbehaves with it.")

                    UI.ComboBox {
                        anchors.verticalCenter: parent.verticalCenter
                        Accessible.name: versionRow.title
                        enabled: !Graphics.busy
                        model: Graphics.nvidiaSeriesList.map((v, i) => ({
                            value: v,
                            text: i === 0 ? qsTr("%1 (newest)").arg(v) : v
                        }))
                        currentIndex: model.findIndex(o => o.value === page.series)
                        onActivated: index => page.series = model[index].value
                    }
                }
            }
        }

        DebianCard {
            visible: !Graphics.canUseNvidiaBuild
        }

        UI.Button {
            visible: page.changing && !Graphics.busy
            text: page.choice === "open" ? qsTr("Go back to the open driver")
                : page.choice === "nvidia-own" && page.installed === "nvidia-own" ? qsTr("Change to version %1").arg(page.series)
                : page.choice === "nvidia-own" ? qsTr("Install NVIDIA's driver, version %1").arg(page.series)
                : qsTr("Install NVIDIA's driver")
            onClicked: Graphics.useDriver(page.choice, page.choice === "nvidia-own" ? page.series : "")
        }
    }

    // While the helper works: the stages it goes through, the same ones the
    // install card shows with Settings closed. Five for an install, two for
    // going back to the open driver.
    UI.Card {
        id: progressCard
        Layout.fillWidth: true
        visible: Graphics.busy
        padding: 18

        property bool details: false

        ColumnLayout {
            width: parent.width
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                UI.Label {
                    Layout.fillWidth: true
                    text: Graphics.plan === "remove" ? qsTr("Going back to the open driver")
                        : Graphics.installingVersion.length > 0 ? qsTr("Installing NVIDIA's driver, version %1").arg(Graphics.installingVersion)
                        : qsTr("Installing NVIDIA's driver")
                    size: 14.5
                    font.weight: UI.Style.weightSemiBold
                    wrapMode: Text.WordWrap
                }

                UI.Label {
                    // Before the first stage starts the helper is waiting
                    // for the password.
                    text: Graphics.stageNumber > 0 ? qsTr("Step %1 of %2").arg(Graphics.stageNumber).arg(Graphics.stages.length) : Graphics.step
                    size: 12.5
                    color: UI.Style.inkMuted
                }
            }

            UI.ProgressBar {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: Graphics.progress
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 9

                Repeater {
                    model: Graphics.stages

                    RowLayout {
                        id: stageRow
                        required property var modelData
                        readonly property string state_: modelData.state

                        Layout.fillWidth: true
                        spacing: 10

                        Item {
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: 16
                            implicitHeight: 16

                            UI.Icon {
                                anchors.centerIn: parent
                                visible: stageRow.state_ === "done" || stageRow.state_ === "failed"
                                name: stageRow.state_ === "failed" ? "close" : "check"
                                size: 16
                                strokeWidth: 2.2
                                color: stageRow.state_ === "failed" ? UI.Style.warning
                                    : UI.Style.dark ? "#8fd3a8" : "#2f7a4f"
                            }

                            UI.UpdateOrbit {
                                anchors.fill: parent
                                visible: stageRow.state_ === "active"
                                running: visible && !UI.Style.reducedMotion
                                stage: "checking"
                                color: UI.Style.accent
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                visible: stageRow.state_ === "pending"
                                width: 6
                                height: 6
                                radius: 3
                                color: UI.Style.inkSubtle
                                opacity: 0.6
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            UI.Label {
                                Layout.fillWidth: true
                                text: stageRow.modelData.title
                                size: 13
                                font.weight: stageRow.state_ === "active" ? UI.Style.weightSemiBold : UI.Style.weightRegular
                                color: stageRow.state_ === "active" ? UI.Style.ink
                                    : stageRow.state_ === "pending" ? UI.Style.inkSubtle
                                    : UI.Style.inkMuted
                                wrapMode: Text.WordWrap
                            }

                            UI.Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: stageRow.modelData.hint
                                size: 12.5
                                color: UI.Style.inkMuted
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }

            UI.Label {
                Layout.fillWidth: true
                Layout.topMargin: 2
                text: qsTr("Save your work while this runs. Once it finishes, apps may not open until the PC restarts.")
                size: 13
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }

            UI.LinkButton {
                Layout.leftMargin: -4
                Layout.topMargin: 2
                text: progressCard.details ? qsTr("Hide details") : qsTr("Show details")
                onClicked: progressCard.details = !progressCard.details
            }

            // What apt, dkms and dracut say, newest at the bottom; it stays
            // at the bottom as lines come in unless scrolled up to read.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 208
                visible: progressCard.details
                radius: 8
                color: UI.Style.dark ? Qt.rgba(9 / 255, 11 / 255, 15 / 255, 0.45) : UI.Style.tone(0.04)
                border.width: 1
                border.color: UI.Style.tone(0.06)

                Flickable {
                    id: logView
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 6
                    anchors.topMargin: 12
                    anchors.bottomMargin: 12
                    clip: true
                    contentWidth: width
                    contentHeight: Math.max(height, logText.implicitHeight)
                    boundsBehavior: Flickable.StopAtBounds
                    T.ScrollBar.vertical: UI.ScrollBar {}

                    property bool following: true
                    function toEnd() {
                        if (following) {
                            contentY = Math.max(0, contentHeight - height);
                        }
                    }
                    onMovementEnded: following = contentY >= contentHeight - height - 4
                    onContentHeightChanged: toEnd()
                    onHeightChanged: toEnd()
                    onVisibleChanged: if (visible) {
                        following = true;
                        toEnd();
                    }

                    Text {
                        id: logText
                        width: logView.width - 8
                        y: Math.max(0, logView.height - implicitHeight)
                        text: Graphics.log
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        lineHeightMode: Text.FixedHeight
                        lineHeight: 17
                        font.family: "Cascadia Mono"
                        font.pixelSize: 12
                        color: UI.Style.inkMuted
                    }
                }
            }
        }
    }

    // Secure Boot: the module was built on this PC, so the firmware has to be
    // told to trust this PC's key. It asks once, at the next restart.
    UI.Card {
        Layout.fillWidth: true
        visible: !Graphics.busy && Graphics.enrolCode.length > 0
        padding: 18

        ColumnLayout {
            width: parent.width
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("One more step at the next restart")
                font.weight: UI.Style.weightSemiBold
                wrapMode: Text.WordWrap
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Secure Boot is on, so your PC needs to trust the key that signed NVIDIA's driver. When it restarts, a blue screen appears before Wild OS. Press a key to continue, then choose Enroll MOK, Continue and Yes, type this code and press Enter, then choose Reboot.")
                wrapMode: Text.WordWrap
                color: UI.Style.inkMuted
            }

            UI.Label {
                text: Graphics.enrolCode
                size: 28
                font.weight: UI.Style.weightSemiBold
                font.letterSpacing: 3
            }

            UI.Label {
                Layout.fillWidth: true
                text: qsTr("Nothing appears on screen as you type it. If the blue screen goes by, Wild OS starts with basic graphics until the key is enrolled. Install again from here to get a new code.")
                size: 13
                color: UI.Style.inkMuted
                wrapMode: Text.WordWrap
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: !Graphics.busy && Graphics.restartNeeded

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "restart"
                title: qsTr("Restart to finish")
                description: Graphics.nvidiaInstalled
                    ? qsTr("Restart now: apps may not open until you do. If the desktop does not appear with NVIDIA's driver, leave the PC on. Wild OS puts the open driver back and restarts by itself within a few minutes.")
                    : qsTr("Restart now: apps may not open until you do. The PC starts with the open driver.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Restart now")
                    onClicked: Graphics.restart()
                }
            }
        }
    }
}
