import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// Windows apps > Windows mode, laid out as WinModeSettings.dc. Every value
// is the Windows mode service's own (WindowsMode, src/windowsmode.h); when
// Windows mode is not installed or not set up the page says so and offers
// the one button that helps.
PageScroll {
    id: page

    readonly property var status: WindowsMode.status
    readonly property var licence: status.licence || ({})
    readonly property var options: status.options || ({})
    // Activating with a licence on a Microsoft account, from the agent:
    // state is starting, open, ending or "".
    readonly property var activation: status.activation || ({ state: "" })
    readonly property bool ready: WindowsMode.state === "ready"
    readonly property string vm: status.vm || ""
    property string message

    function show(result) {
        page.message = result || "";
    }

    UI.Card {
        Layout.fillWidth: true
        visible: !page.ready

        Column {
            width: parent.width

            UI.ListRow {
                title: !WindowsMode.installed ? qsTr("Windows mode isn't installed")
                     : WindowsMode.state === "setup" ? qsTr("Setting up Windows mode")
                     : WindowsMode.state === "failed" ? qsTr("Windows mode couldn't finish setting up")
                     : qsTr("Windows mode isn't set up")
                description: !WindowsMode.installed ? qsTr("Get Windows mode from the Store to run Windows programs like Office and Photoshop in their own windows.")
                     : WindowsMode.state === "setup" ? qsTr("%1% done.").arg(page.status.percent || 0) + " " + (page.status.left || "")
                     : WindowsMode.state === "failed" ? ((page.status.problem || {}).text || qsTr("Nothing was left half installed."))
                     : qsTr("Run Windows programs like Office and Photoshop in their own windows, using the Windows licence built into this PC.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: WindowsMode.installed
                    kind: "primary"
                    text: WindowsMode.state === "setup" ? qsTr("Show progress") : WindowsMode.state === "failed" ? qsTr("Try again") : qsTr("Set up")
                    onClicked: WindowsMode.openSetup()
                }

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !WindowsMode.installed && System.storeApp.length > 0
                    text: qsTr("Open the Store")
                    onClicked: Qt.openUrlExternally("appstream://org.wildos.winmode")
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: page.ready
        spacing: 12

        Repeater {
            model: [
                {
                    label: qsTr("Status"),
                    value: page.vm === "running" ? qsTr("Running") : page.vm === "paused" ? qsTr("Paused") : page.vm === "saved" ? qsTr("Saved to disk") : qsTr("Off"),
                    detail: page.vm === "running" ? qsTr("%1 Windows apps open").arg((page.status.apps || []).filter(a => a.open).length)
                          : page.vm === "paused" ? qsTr("Opens in about 1 second")
                          : page.vm === "saved" ? qsTr("Opens in about 5 seconds") : qsTr("Opens in about 30 seconds")
                },
                {
                    label: qsTr("Memory"),
                    // Running, what Windows itself uses out of its memory;
                    // memoryHeld is what Windows mode takes from this PC,
                    // which can be above memoryTotal, so never "of" it.
                    value: page.vm === "running" && page.status.memoryUsed > 0 && page.status.memoryTotal > 0
                        ? qsTr("%1 of %2").arg(WindowsMode.size(page.status.memoryUsed)).arg(WindowsMode.size(page.status.memoryTotal))
                        : page.status.memoryHeld > 0 ? qsTr("%1 held").arg(WindowsMode.size(page.status.memoryHeld)) : qsTr("None held"),
                    detail: page.vm === "paused" ? qsTr("No CPU while paused") : page.vm === "running" ? qsTr("Handed back when unused") : qsTr("Nothing in use")
                },
                {
                    label: qsTr("Space"),
                    value: WindowsMode.size(page.status.diskBytes) || qsTr("Unknown"),
                    detail: page.options.office ? qsTr("Windows and Microsoft 365") : "Windows"
                }
            ]

            UI.Card {
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: tileColumn.implicitHeight + 28

                Column {
                    id: tileColumn
                    x: 16
                    y: 14
                    width: parent.width - 32
                    spacing: 4

                    UI.Label {
                        text: modelData.label
                        size: 12
                        color: UI.Style.inkMuted
                    }

                    UI.Label {
                        text: modelData.value
                        size: 18
                        font.weight: UI.Style.weightSemiBold
                    }

                    UI.Label {
                        text: modelData.detail
                        size: 12
                        color: UI.Style.inkMuted
                    }
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.ready

        Column {
            width: parent.width

            UI.ListRow {
                minHeight: 54
                title: qsTr("Licence")
                description: {
                    const edition = page.licence.edition === "home" ? "Windows 11 Home" : page.licence.edition === "pro" ? "Windows 11 Pro" : "Windows 11";
                    if (page.licence.source === "none") {
                        return qsTr("%1, not activated").arg(edition);
                    }
                    const how = page.licence.source === "key" ? qsTr("your product key ending %1").arg(page.licence.keyEnd || "")
                              : page.licence.source === "account" ? qsTr("the licence on your Microsoft account")
                              : qsTr("this PC's built-in licence");
                    return page.licence.activated === true ? qsTr("%1, activated with %2").arg(edition).arg(how) : qsTr("%1, to be activated with %2").arg(edition).arg(how);
                }

                UI.Chip {
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.licence.activated === true ? qsTr("Activated") : qsTr("Not activated")
                    tone: page.licence.activated === true ? "success" : "warning"
                }

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.licence.source === "none" ? qsTr("Add a key") : qsTr("Change key")
                    onClicked: keyDialog.open()
                }
            }

            UI.ListRow {
                minHeight: 54
                visible: page.licence.activated !== true || page.activation.state !== ""
                title: qsTr("Use a licence on my Microsoft account")
                description: page.activation.state !== ""
                    ? qsTr("Under way in the Activate Windows window.")
                    : qsTr("For Windows 11 Pro activated on another PC with your Microsoft account. Microsoft may let you move it here.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.activation.state !== "" ? qsTr("Show steps") : qsTr("Start")
                    onClicked: accountDialog.open()
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("When no Windows app is open")
                description: {
                    switch (page.options.whenIdle) {
                    case "memory": return qsTr("Kept ready in memory, using no processor time");
                    case "disk": return qsTr("Saved to disk after a minute, so its memory is free");
                    case "shutdown": return qsTr("Windows shuts down after five minutes");
                    default: return qsTr("Automatic: kept in memory for 15 minutes, then saved to disk, at once on battery");
                    }
                }

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("When no Windows app is open")
                    model: [
                        { value: "automatic", text: qsTr("Automatic") },
                        { value: "memory", text: qsTr("Keep ready in memory") },
                        { value: "disk", text: qsTr("Save to disk") },
                        { value: "shutdown", text: qsTr("Shut down Windows") }
                    ]
                    currentIndex: model.findIndex(o => o.value === (page.options.whenIdle || "automatic"))
                    onActivated: index => page.show(WindowsMode.setOption("whenIdle", model[index].value))
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Memory Windows mode can use")
                // Windows only takes a new limit when it starts from off, so
                // until then the row says plainly that the change is waiting.
                description: page.status.memoryPending
                    ? qsTr("Windows gets %1 GB when it next starts. Loomra OS restarts it by itself once no Windows app is open.").arg(page.options.memoryGb || 4)
                    : qsTr("Unused memory is handed back to Loomra OS. A change applies once no Windows app is open, when Windows restarts.")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Memory limit")
                    model: WindowsMode.memoryChoices
                    currentIndex: model.findIndex(o => o.value === (page.options.memoryGb || 4))
                    onActivated: index => page.show(WindowsMode.setOption("memoryGb", String(model[index].value)))
                }
            }

            // Graphics for Windows (wildos-winmode's gpu.py): Automatic takes a
            // slice of Intel's built-in graphics where that is safe; a whole
            // graphics device is only ever given to Windows by choice here.
            // Every choice the PC has is listed with its state: ready, after a
            // restart (Loomra OS makes the change), or not possible and why. The
            // drop-down can't grey a choice out, so picking one that isn't
            // possible only says why under the row.
            UI.ListRow {
                id: graphicsRow

                readonly property var gpu: page.status.gpu || ({})
                readonly property var next: graphicsRow.gpu.next || ({})
                readonly property var auto: graphicsRow.gpu.auto || ({})
                readonly property var setting: graphicsRow.gpu.setting || ({ mode: "auto" })
                readonly property string choice: graphicsRow.setting.mode === "spare" || graphicsRow.setting.mode === "slice"
                    ? graphicsRow.setting.mode + ":" + graphicsRow.setting.device : (graphicsRow.setting.mode || "auto")
                readonly property var choices: {
                    const list = (graphicsRow.gpu.options || []).map(o => ({ value: o.route + ":" + o.address, option: o,
                        text: graphicsRow.optionText(o) }));
                    if (graphicsRow.choice.indexOf(":") > 0 && !list.some(o => o.value === graphicsRow.choice))
                        list.push({ value: graphicsRow.choice, text: graphicsRow.optionName(graphicsRow.setting.mode, graphicsRow.setting.device),
                                    option: { status: "unavailable", reason: "" } });
                    return [{ value: "auto", text: qsTr("Automatic") }, { value: "off", text: qsTr("None") }].concat(list);
                }
                // A choice picked that this PC can't have, until the next pick.
                property var refused: null

                function deviceName(address) {
                    const n = (graphicsRow.gpu.names || {})[address] || "";
                    return n === "Intel built-in graphics" ? qsTr("Intel built-in graphics") : (n || qsTr("graphics card"));
                }
                function heldName() {
                    const names = graphicsRow.gpu.names || {};
                    return graphicsRow.deviceName((graphicsRow.gpu.devices || []).find(d => names[d]) || "");
                }
                function optionName(route, address) {
                    return route === "slice" ? qsTr("Give Windows a share of the %1").arg(graphicsRow.deviceName(address))
                        : qsTr("Give Windows the %1").arg(graphicsRow.deviceName(address));
                }
                function optionText(o) {
                    const name = graphicsRow.optionName(o.route, o.address);
                    return o.status === "restart" ? qsTr("%1 (needs a restart)").arg(name)
                        : o.status === "unavailable" ? qsTr("%1 (not available)").arg(name) : name;
                }
                function reasonText(reason) {
                    switch (reason) {
                    case "screens": return qsTr("It shows your screens.");
                    case "boot": return qsTr("This PC starts up on it.");
                    case "only-one": return qsTr("Loomra OS needs it, as this PC has no other graphics.");
                    case "group": return qsTr("It shares its IOMMU group with other devices.");
                    case "memory": return qsTr("This PC needs 15 GB of memory or more.");
                    case "firmware": return qsTr("The IOMMU is off in this PC's firmware settings.");
                    case "generation": return qsTr("This generation of Intel graphics can't keep a share apart from Loomra OS.");
                    case "no-slices": return qsTr("This graphics can't be split into shares.");
                    case "faulted": return qsTr("It stopped working properly with Windows before.");
                    default: return qsTr("It isn't on this PC now.");
                    }
                }
                function restartText(needs) {
                    const what = (needs || []).map(n => n === "driver" ? qsTr("Intel graphics switches to its newer driver.")
                        : qsTr("Loomra OS includes the built-in graphics in the IOMMU."));
                    return qsTr("Needs a restart. %1").arg(what.join(" "));
                }
                function autoText() {
                    if (graphicsRow.auto.route === "slice")
                        return graphicsRow.auto.restart
                            ? qsTr("Automatic gives Windows a share of the %1 after this PC restarts.").arg(graphicsRow.deviceName(graphicsRow.auto.device))
                            : qsTr("Automatic gives Windows a share of the %1.").arg(graphicsRow.deviceName(graphicsRow.auto.device));
                    return graphicsRow.auto.suggest
                        ? qsTr("Automatic gives Windows nothing on this PC. Choose \"%1\" instead.").arg((graphicsRow.choices.find(o => o.value === graphicsRow.auto.suggest) || { text: "" }).text)
                        : qsTr("This PC has no graphics Windows can share, so Windows draws on the processor.");
                }

                minHeight: 54
                visible: !!page.status.gpu
                title: qsTr("Graphics for Windows")
                description: {
                    if (graphicsRow.refused)
                        return qsTr("%1 isn't possible. %2").arg(graphicsRow.optionName(graphicsRow.refused.route, graphicsRow.refused.address))
                            .arg(graphicsRow.reasonText(graphicsRow.refused.reason));
                    if (graphicsRow.choice === "off")
                        return qsTr("None. Windows draws on the processor.");
                    if (graphicsRow.next.restart)
                        return graphicsRow.restartText(graphicsRow.next.needs);
                    if (graphicsRow.gpu.route === "slice")
                        return qsTr("Windows has a share of the built-in graphics.");
                    if (graphicsRow.gpu.route === "spare")
                        return qsTr("Windows has the %1. Loomra OS can't use it meanwhile, and Windows shuts down instead of saving to disk.").arg(graphicsRow.heldName());
                    if (graphicsRow.next.route === "slice")
                        return qsTr("Windows gets a share of the built-in graphics when it next starts, once no Windows app is open.");
                    if (graphicsRow.next.route === "spare")
                        return qsTr("Windows gets the %1 when it next starts, once no Windows app is open.").arg(graphicsRow.deviceName(graphicsRow.next.device));
                    const picked = graphicsRow.choices.find(o => o.value === graphicsRow.choice);
                    if (picked && picked.option && picked.option.status === "unavailable")
                        return qsTr("%1 isn't possible. %2").arg(graphicsRow.optionName(picked.option.route || graphicsRow.setting.mode, graphicsRow.setting.device))
                            .arg(graphicsRow.reasonText(picked.option.reason));
                    return graphicsRow.autoText();
                }

                UI.ComboBox {
                    id: graphicsBox
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Graphics for Windows")
                    model: graphicsRow.choices
                    currentIndex: Math.max(0, model.findIndex(o => o.value === graphicsRow.choice))
                    onActivated: index => {
                        const picked = model[index];
                        if (picked.option && picked.option.status === "unavailable") {
                            graphicsRow.refused = picked.option;
                            currentIndex = Qt.binding(() => Math.max(0, model.findIndex(o => o.value === graphicsRow.choice)));
                            return;
                        }
                        graphicsRow.refused = null;
                        page.show(WindowsMode.setOption("graphics", picked.value));
                    }
                }
            }

            // A shortcut: the switch lives in System > Power and battery, because
            // it speeds up the whole PC, not only Windows mode.
            UI.ListRow {
                minHeight: 54
                visible: Processor.threadsAvailable
                title: qsTr("Use every processor thread")
                description: Processor.everyThreadLocked
                    ? qsTr("Off while extra processor protection is on.")
                    : qsTr("Faster Windows apps and games. Set in Power and battery.")
                status: Processor.everyThread && !Processor.everyThreadLocked ? qsTr("On") : qsTr("Off")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Change")
                    onClicked: Navigator.open("power")
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Folders Windows apps can see")
                description: {
                    const list = (page.options.folders || []).map(f => page.folderName(f));
                    if (list.length === 0) {
                        return qsTr("None. Windows apps can't open or save your files.");
                    }
                    return list.length === 1 ? list[0] : qsTr("%1 and %2").arg(list.slice(0, -1).join(", ")).arg(list[list.length - 1]);
                }

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Change")
                    onClicked: foldersDialog.open()
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Camera and microphone")
                description: {
                    switch (page.options.devices) {
                    case "always": return qsTr("Windows apps always get them");
                    case "never": return qsTr("Windows apps never get them");
                    default: return qsTr("Ask each time a Windows app wants them, like any other app");
                    }
                }

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Camera and microphone")
                    model: [
                        { value: "ask", text: qsTr("Ask each time") },
                        { value: "always", text: qsTr("Always allow") },
                        { value: "never", text: qsTr("Never allow") }
                    ]
                    currentIndex: model.findIndex(o => o.value === (page.options.devices || "ask"))
                    onActivated: index => page.show(WindowsMode.setOption("devices", model[index].value))
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Printers")
                description: page.options.printers === false ? qsTr("Windows apps can't print to this PC's printers")
                                                             : qsTr("Windows apps can print to this PC's printers")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Printers")
                    checked: page.options.printers !== false
                    onToggled: page.show(WindowsMode.setOption("printers", checked ? "on" : "off"))
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Windows and Office updates")
                description: qsTr("Monthly updates install a week after Microsoft releases them.")
                    + (page.status.officeVersion ? " Microsoft 365 " + page.status.officeVersion + "." : "")

            }
        }
    }

    // Devices that only work with Windows. The service (winmode/usb.py)
    // remembers each choice and hands the device over whenever Windows
    // runs; this lists what is plugged in and says plainly why a device
    // stays with Loomra OS.
    ColumnLayout {
        id: usbSection
        Layout.fillWidth: true
        visible: page.ready
        spacing: 10

        onVisibleChanged: if (visible) WindowsUsb.reload()
        Component.onCompleted: if (visible) WindowsUsb.reload()

        function kindName(kind) {
            switch (kind) {
            case "printer": return qsTr("Printer");
            case "audio": return qsTr("Sound device");
            case "camera": return qsTr("Camera");
            case "scanner": return qsTr("Scanner or camera");
            case "storage": return qsTr("Drive");
            case "smartcard": return qsTr("Card reader");
            case "wireless": return qsTr("Wireless adapter");
            case "network": return qsTr("Network adapter");
            default: return qsTr("USB device");
            }
        }

        function icon(device) {
            if (device.problem === "keyboard") return "keyboard";
            if (device.problem === "pointer") return "mouse";
            switch (device.kind) {
            case "printer": case "scanner": return "printer";
            case "audio": return "sound";
            case "camera": return "camera";
            case "storage": return "drive";
            case "wireless": return "bluetooth";
            case "network": return "ethernet";
            default: return "usb";
            }
        }

        function describe(device) {
            switch (device.state) {
            case "windows": return qsTr("In use by Windows");
            case "blocked": return WindowsUsb.canAllow ? qsTr("Blocked by USB protection until you allow it")
                                                       : qsTr("Blocked by USB protection. Allow it from the shield on the taskbar.");
            case "refused":
                if (device.problem === "keyboard") return qsTr("You type into Loomra OS with it, so it stays here");
                if (device.problem === "pointer") return qsTr("You move the pointer in Loomra OS with it, so it stays here");
                return qsTr("Loomra OS runs from this drive, so it stays here");
            case "waiting":
                if (device.problem === "in-use") return qsTr("Goes to Windows once you eject it in Files");
                if (device.problem === "full") return qsTr("Windows can't take any more devices. Switch one off first.");
                if (device.problem === "failed") return qsTr("Windows couldn't take it. Unplug it and plug it back in.");
                return WindowsUsb.running ? qsTr("Going to Windows") : qsTr("Goes to Windows when a Windows app opens");
            default:
                return device.problem === "in-use" ? qsTr("In use by Loomra OS. Eject it in Files before Windows can have it.") : qsTr("Used by Loomra OS");
            }
        }

        Connections {
            target: WindowsUsb
            function onFailed(message) {
                page.show(message);
            }
        }

        SectionTitle {
            text: qsTr("USB devices")
        }

        UI.Label {
            Layout.fillWidth: true
            text: qsTr("For a device that only works with Windows, such as a licence dongle, label printer or scanner. Loomra OS gets it back when you switch it off or Windows stops.")
            size: 12
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    id: usbList
                    model: WindowsUsb.devices

                    UI.ListRow {
                        id: usbRow
                        required property var modelData
                        readonly property bool problem: modelData.state === "blocked"
                            || modelData.problem === "full" || modelData.problem === "failed"
                        minHeight: 54
                        iconName: usbSection.icon(modelData)
                        title: modelData.name || usbSection.kindName(modelData.kind)
                        description: usbSection.describe(modelData)
                        descriptionColor: problem ? UI.Style.warning : UI.Style.inkMuted

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: usbRow.modelData.state === "blocked" && WindowsUsb.canAllow
                            text: qsTr("Allow once")
                            busy: WindowsUsb.busy === usbRow.modelData.port
                            enabled: WindowsUsb.busy.length === 0
                            Accessible.name: qsTr("Allow %1 once").arg(usbRow.title)
                            onClicked: WindowsUsb.allow(usbRow.modelData.port)
                        }

                        UI.Toggle {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: usbRow.modelData.state !== "blocked" || usbRow.modelData.use
                            text: qsTr("Use in Windows")
                            checked: usbRow.modelData.use
                            locked: usbRow.modelData.state === "refused"
                            lockedReason: usbRow.description
                            enabled: WindowsUsb.busy.length === 0
                            Accessible.name: qsTr("Use %1 in Windows").arg(usbRow.title)
                            onToggled: WindowsUsb.setUse(usbRow.modelData.port, checked)
                        }
                    }
                }

                UI.ListRow {
                    visible: WindowsUsb.loaded && usbList.count === 0
                    iconName: "usb"
                    title: qsTr("No USB devices plugged in")
                    description: qsTr("Plug in a device and it appears here.")
                }
            }
        }
    }

    // Recent problems (#237): the last Windows apps that didn't open and
    // why, each with its whole story to copy into a report, then the last
    // app opened and where its time went (the agent's launch records:
    // problems.recent and launchlog.summary). Open by itself when the
    // newest problem is under an hour old, as it is after Details on the
    // notification that said it.
    UI.Expander {
        id: lastLaunch
        readonly property var launch: page.status.lastLaunchSummary || null
        readonly property var problems: page.status.recentProblems || []
        readonly property bool opened: launch !== null && launch.result === "visible"
        property string copied
        property string copyError
        Layout.fillWidth: true
        visible: page.ready && (launch !== null || problems.length > 0)
        iconName: problems.length > 0 ? "warning" : "app-window"
        title: problems.length > 0 ? qsTr("Recent problems") : qsTr("Last app opened")
        description: {
            if (problems.length > 0) {
                return problems.length === 1 ? qsTr("1 Windows app didn't open in the last two weeks")
                    : qsTr("%n Windows apps didn't open in the last two weeks", "", problems.length);
            }
            return launch ? lastLaunch.outcome(launch.app, launch.result, launch.reason, launch.seconds) : "";
        }
        // The status comes after the page, so this waits for it, once.
        property bool openedForProblem: false
        onProblemsChanged: {
            if (!openedForProblem && problems.length > 0 && Date.now() - lastLaunch.when(problems[0].at).getTime() < 3600000) {
                openedForProblem = true;
                expanded = true;
            }
        }

        // The agent's "2026-12-17T09:03:00", in this PC's own time.
        function when(at) {
            const m = /^(\d+)-(\d+)-(\d+)T(\d+):(\d+):(\d+)/.exec(at || "");
            return m ? new Date(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]) : new Date(NaN);
        }

        function outcome(app, result, reason, seconds) {
            if (result === "visible") {
                return qsTr("%1 opened in %2 s").arg(app).arg(Number(seconds || 0).toLocaleString(Qt.locale(), "f", 1));
            }
            return lastLaunch.why(app, reason, "");
        }

        // Each kind of failure the agent records, in plain words; its own
        // English sentence for a kind newer than this page.
        function why(app, reason, message) {
            switch (reason) {
            case "hidden": return qsTr("%1 started, but Windows kept its window hidden").arg(app);
            case "no_window": return qsTr("%1 didn't show a window").arg(app);
            case "closed": return qsTr("%1 closed before it opened").arg(app);
            case "connection_lost": return qsTr("The connection to Windows ended while %1 was opening").arg(app);
            case "cancelled": return qsTr("Opening %1 was cancelled").arg(app);
            case "no_result": return qsTr("%1 didn't open, and Windows mode never heard why").arg(app);
            case "setting_up": return qsTr("Windows mode was still being set up");
            case "busy": return qsTr("Windows mode was busy");
            case "not_set_up": return qsTr("Windows mode isn't set up on this PC");
            case "other_account": return qsTr("Windows mode on this PC is set up for another account");
            case "out_of_memory": return qsTr("Windows couldn't start because this PC was short of free memory");
            case "disk_full": return qsTr("Windows couldn't start because this PC's disk was full");
            case "no_virtualisation": return qsTr("Windows couldn't start because virtualisation isn't available");
            case "libvirt_down": return qsTr("The part of Loomra OS that runs Windows didn't answer");
            case "drive_busy": return qsTr("Windows couldn't start because Loomra OS was using its drive");
            case "guest_agent_timeout": return qsTr("Windows started but stopped responding");
            case "remote_desktop_timeout": return qsTr("Windows started but didn't let Loomra OS connect");
            case "timeout": return qsTr("Windows took too long to start");
            case "start_failed": return qsTr("Windows couldn't start");
            case "service_not_answering":
            case "agent_not_answering": return qsTr("Windows mode didn't answer");
            case "no_password": return qsTr("Windows mode couldn't sign in to Windows");
            case "auth_failed": return qsTr("Windows didn't accept Windows mode's sign-in");
            case "connect_failed": return qsTr("Loomra OS couldn't connect to Windows");
            case "client_failed": return qsTr("Loomra OS couldn't open the window for %1").arg(app);
            case "launch_failed": return qsTr("Windows couldn't start %1").arg(app);
            case "session_timeout": return qsTr("Windows signed in but wasn't ready to open %1 in time").arg(app);
            default: return message.length > 0 ? message.replace(/\.$/, "") : qsTr("%1 didn't open").arg(app);
            }
        }

        Column {
            width: parent.width
            spacing: 6

            Repeater {
                model: lastLaunch.problems

                UI.ListRow {
                    id: problemRow
                    required property var modelData
                    required property int index
                    width: parent.width
                    divider: index > 0
                    title: qsTr("%1, %2").arg(modelData.app || qsTr("A Windows app")).arg(Format.dayAndTime(lastLaunch.when(modelData.at)))
                    description: lastLaunch.copied === modelData.launch ? qsTr("Details copied. Paste them into your report.")
                        : lastLaunch.copyError.length > 0 && lastLaunch.copied === "!" + modelData.launch ? lastLaunch.copyError
                        : lastLaunch.why(modelData.app, modelData.reason, modelData.message || "")

                    UI.Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Copy details")
                        Accessible.name: qsTr("Copy the details of %1 not opening").arg(problemRow.modelData.app)
                        onClicked: WindowsMode.copyLaunchDetails(problemRow.modelData.launch)
                    }
                }
            }

            UI.Label {
                width: parent.width
                visible: lastLaunch.problems.length > 0 && lastLaunch.launch !== null
                topPadding: 8
                font.weight: UI.Style.weightSemiBold
                text: qsTr("Last app opened")
            }

            UI.Label {
                width: parent.width
                visible: lastLaunch.problems.length > 0 && lastLaunch.launch !== null
                wrapMode: Text.Wrap
                text: lastLaunch.launch ? lastLaunch.outcome(lastLaunch.launch.app, lastLaunch.launch.result, lastLaunch.launch.reason,
                                                             lastLaunch.launch.seconds) : ""
            }

            UI.Label {
                width: parent.width
                visible: lastLaunch.launch !== null
                wrapMode: Text.Wrap
                color: UI.Style.inkMuted
                text: {
                    switch (lastLaunch.launch ? lastLaunch.launch.from : "") {
                    case "stopped": return qsTr("Windows was off.");
                    case "saved": return qsTr("Windows was saved to disk.");
                    case "paused": return qsTr("Windows was paused.");
                    default: return qsTr("Windows was already running.");
                    }
                }
            }

            Repeater {
                model: lastLaunch.launch ? lastLaunch.launch.stages || [] : []

                RowLayout {
                    required property var modelData
                    width: parent.width

                    UI.Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: {
                            switch (modelData.stage) {
                            case "starting": return qsTr("Starting Windows");
                            case "preparing": return qsTr("Getting Windows ready");
                            case "signing_in": return qsTr("Signing in");
                            case "opening": return qsTr("Opening %1").arg(lastLaunch.launch.app);
                            default: return qsTr("Almost ready");
                            }
                        }
                    }

                    UI.Label {
                        color: UI.Style.inkMuted
                        text: qsTr("%1 s").arg(Number(modelData.seconds).toLocaleString(Qt.locale(), "f", 1))
                    }
                }
            }

            Item {
                width: 1
                height: 6
            }

            Row {
                spacing: 8

                UI.Button {
                    text: qsTr("Send a report")
                    onClicked: {
                        if (!WindowsMode.sendReport()) {
                            page.show(qsTr("Report a problem isn't installed on this PC."));
                        }
                    }
                }
            }
        }

        Connections {
            target: WindowsMode
            function onDetailsCopied(launchId, result) {
                lastLaunch.copyError = result;
                lastLaunch.copied = result.length > 0 ? "!" + launchId : launchId;
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true
        visible: page.ready

        Column {
            width: parent.width

            UI.ListRow {
                minHeight: 54
                title: qsTr("Troubleshooting")
                description: qsTr("Open the whole Windows desktop in a window, for Windows' own settings or an installer that needs it. Your Windows apps join it until you close it.")

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    UI.Button {
                        text: qsTr("Windows desktop")
                        onClicked: page.show(WindowsMode.openDesktop())
                    }

                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Windows password")
                description: qsTr("Windows mode signs in for you with a password of its own. Windows asks for it now and then, for activation or an installer that needs an administrator.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Show")
                    onClicked: passwordDialog.open()
                }
            }

            UI.ListRow {
                minHeight: 54
                title: qsTr("Remove Windows mode")
                description: WindowsMode.removing ? qsTr("Removing Windows. This can take a minute.")
                    : qsTr("Deletes Windows and the programs in it, to free the space or to set Windows mode up again from the start. Your documents stay in your folders.")

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Remove")
                    busy: WindowsMode.removing
                    enabled: !WindowsMode.removing
                    onClicked: removeDialog.open()
                }
            }
        }
    }

    UI.Label {
        Layout.fillWidth: true
        visible: page.message.length > 0
        text: page.message
        size: 13
        color: UI.Style.warning
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    // The dialog stays open while the key goes in, which can take a few
    // minutes when Windows has to start first, and says how it went.
    UI.Dialog {
        id: keyDialog
        title: qsTr("Change the Windows product key")
        text: qsTr("Windows checks the key with Microsoft and activates with it. The key from this PC's firmware stays where it is.")
        closePolicy: WindowsMode.activating ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape

        property string keyProblem

        onOpened: {
            keyField.text = "";
            keyProblem = "";
        }

        Connections {
            target: WindowsMode
            function onProductKeyDone(answer) {
                if (answer === "") {
                    keyDialog.close();
                    page.show("");
                } else {
                    keyDialog.keyProblem = answer;
                }
            }
        }

        UI.TextField {
            id: keyField
            Layout.fillWidth: true
            enabled: !WindowsMode.activating
            placeholderText: "XXXXX-XXXXX-XXXXX-XXXXX-XXXXX"
            // Room for a pasted key with spaces round its dashes; shaping
            // cuts it to 25 characters.
            maximumLength: 64
            error: text.length >= 25 && !WindowsMode.keyShapeValid(text)
            Accessible.name: qsTr("Windows product key")

            // The text after the last edit, to tell when an edit removed
            // nothing but a dash.
            property string shaped: ""
            property bool forwardDelete: false

            Keys.onDeletePressed: event => {
                forwardDelete = true;
                event.accepted = false;
                // The edit happens during this key press, so a Delete that removed
                // nothing must not count for a later Backspace.
                Qt.callLater(() => forwardDelete = false);
            }

            // Capitals and a dash after every five, as Windows' own key box
            // does, however the key is typed or pasted.
            onTextEdited: {
                let typed = text;
                let cursor = cursorPosition;
                if (typed.length === shaped.length - 1) {
                    let i = 0;
                    while (i < typed.length && typed[i] === shaped[i]) {
                        i++;
                    }
                    // The dash would only come straight back, so the
                    // character beside it goes instead.
                    if (shaped[i] === "-" && shaped.slice(i + 1) === typed.slice(i)) {
                        if (forwardDelete) {
                            typed = typed.slice(0, i) + typed.slice(i + 1);
                        } else if (i > 0) {
                            typed = typed.slice(0, i - 1) + typed.slice(i);
                            cursor = i - 1;
                        }
                    }
                }
                forwardDelete = false;
                const before = Math.min(25, typed.slice(0, cursor).replace(/[^0-9a-z]/gi, "").length);
                const next = typed.toUpperCase().replace(/[^0-9A-Z]/g, "").slice(0, 25).replace(/(.{5})(?=.)/g, "$1-");
                shaped = next;
                if (next !== text) {
                    text = next;
                }
                cursorPosition = before + Math.floor(Math.max(before - 1, 0) / 5);
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: WindowsMode.activating ? qsTr("Activating Windows. If Windows was asleep it starts first, which can take a few minutes.")
                                         : keyDialog.keyProblem
            size: 13
            color: WindowsMode.activating ? UI.Style.inkStatus : UI.Style.warning
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            Accessible.role: Accessible.AlertMessage
        }

        buttons: [
            UI.Button {
                text: qsTr("Use this PC's licence")
                visible: page.licence.source !== "firmware"
                enabled: !WindowsMode.activating
                onClicked: {
                    keyDialog.keyProblem = "";
                    WindowsMode.setProductKey("firmware");
                }
            },
            UI.Button {
                text: qsTr("Cancel")
                enabled: !WindowsMode.activating
                onClicked: keyDialog.close()
            },
            UI.Button {
                kind: "primary"
                text: WindowsMode.activating ? qsTr("Activating") : qsTr("Use this key")
                enabled: !WindowsMode.activating && WindowsMode.keyShapeValid(keyField.text)
                onClicked: {
                    keyDialog.keyProblem = "";
                    WindowsMode.setProductKey(keyField.text);
                }
            }
        ]
    }

    // Activating with a Microsoft account (wildos-winmode, activation.py):
    // what happens before it starts, the steps while the Activate Windows
    // window is open, and how it went. The agent keeps the state, so closing
    // Settings part way and coming back shows the steps again.
    UI.Dialog {
        id: accountDialog
        size: "large"
        title: qsTr("Use a licence on my Microsoft account")
        closePolicy: phase === "intro" || phase === "result" ? T.Popup.CloseOnEscape : T.Popup.NoAutoClose

        // Set once Start is pressed, so the result shows instead of the
        // introduction when the activation ends.
        property bool started
        property string problem
        property string secret
        readonly property string phase: page.activation.state === "starting" ? "starting"
            : page.activation.state === "open" ? "open"
            : page.activation.state === "ending" ? "ending"
            : started && page.activation.result ? "result" : "intro"
        readonly property var outcome: page.activation.result || ({})

        text: {
            switch (phase) {
            case "starting":
                return qsTr("Starting Windows and adding the account for activating. This can take a minute or two, and Windows takes a moment more to sign in to a new account the first time.");
            case "open":
                return qsTr("The Activate Windows window is signed in to an account made just for this. In it:");
            case "ending":
                return qsTr("Signing out of the account for activating and removing it.");
            case "result":
                if (outcome.already) {
                    return qsTr("Windows is already activated, so there's nothing to move.");
                }
                if (outcome.activated) {
                    return qsTr("Windows is activated. The activation belongs to Windows mode's virtual PC, so it stays now the account for activating is removed.")
                        + (outcome.message ? " " + outcome.message : "");
                }
                return qsTr("Windows isn't activated.") + " "
                    + (outcome.message ? outcome.message : qsTr("The account for activating is removed."))
                    + " " + qsTr("You can try again, add a product key, or activate by phone: open the Windows desktop from Troubleshooting and run slui 4.");
            default:
                return qsTr("Windows mode adds a second Windows account just for this and opens the Windows desktop signed in to it, where you sign in to your Microsoft account and use Microsoft's activation troubleshooter. Afterwards Windows mode removes the account. Your own Windows account isn't changed, and Windows apps you have open leave the screen until it's done.");
            }
        }

        onOpened: {
            problem = "";
            started = page.activation.state !== "";
            secret = phase === "open" ? WindowsMode.activationPassword() : "";
        }
        onClosed: secret = ""
        onPhaseChanged: secret = phase === "open" ? WindowsMode.activationPassword() : ""

        Connections {
            target: WindowsMode
            function onAccountActivationDone(answer) {
                accountDialog.problem = answer;
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: accountDialog.phase === "intro"
            text: qsTr("The activation belongs to this virtual PC, so it stays after the account is removed. Microsoft only moves some licences: one that came from a free upgrade of a PC's original Windows often won't move to different hardware. If yours doesn't, a product key or activating by phone are the other ways.")
            size: 14
            color: UI.Style.inkStatus
            lineHeight: 1.55
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        Repeater {
            model: accountDialog.phase === "open" ? [
                qsTr("1. Open Settings, then Accounts, then Your info, and choose Sign in with a Microsoft account instead. When Windows asks for this account's current password, paste this one:"),
                qsTr("2. Then in Settings, open System, then Activation. Choose Troubleshoot, and when it has finished, I recently changed hardware on this device."),
                qsTr("3. Pick this device from the list and choose Activate. If Windows asks you to set up a PIN, it goes with the account.")
            ] : []

            ColumnLayout {
                required property string modelData
                required property int index
                Layout.fillWidth: true
                spacing: 8

                UI.Label {
                    Layout.fillWidth: true
                    text: modelData
                    size: 14
                    lineHeight: 1.4
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: index === 0 && accountDialog.secret.length > 0
                    spacing: 8

                    UI.TextField {
                        Layout.fillWidth: true
                        text: accountDialog.secret
                        readOnly: true
                        selectByMouse: true
                        font.family: "monospace"
                        Accessible.name: qsTr("Password of the account for activating")
                    }

                    UI.Button {
                        text: qsTr("Copy")
                        onClicked: WindowsMode.copySecret(accountDialog.secret)
                    }
                }
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: accountDialog.phase === "open"
            text: qsTr("Windows mode checks every few seconds and finishes by itself once Windows says it's activated. Done or Cancel removes the account straight away.")
            size: 13
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Label {
            Layout.fillWidth: true
            visible: text.length > 0 && accountDialog.phase !== "result"
            text: accountDialog.problem
            size: 13
            color: UI.Style.warning
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            Accessible.role: Accessible.AlertMessage
        }

        buttons: [
            UI.Button {
                visible: accountDialog.phase === "intro"
                text: qsTr("Cancel")
                onClicked: accountDialog.close()
            },
            UI.Button {
                visible: accountDialog.phase === "intro"
                kind: "primary"
                text: qsTr("Open the Windows desktop")
                onClicked: {
                    accountDialog.problem = "";
                    accountDialog.started = true;
                    WindowsMode.activateWithAccount();
                }
            },
            UI.Button {
                visible: accountDialog.phase === "open"
                text: qsTr("Cancel")
                onClicked: WindowsMode.endAccountActivation()
            },
            UI.Button {
                visible: accountDialog.phase === "open"
                kind: "primary"
                text: qsTr("Done")
                onClicked: WindowsMode.endAccountActivation()
            },
            UI.Button {
                visible: accountDialog.phase === "starting" || accountDialog.phase === "ending"
                kind: "primary"
                text: accountDialog.phase === "starting" ? qsTr("Starting") : qsTr("Removing the account")
                busy: true
                enabled: false
            },
            UI.Button {
                visible: accountDialog.phase === "result"
                kind: "primary"
                text: qsTr("Close")
                onClicked: accountDialog.close()
            }
        ]
    }

    // A shared folder's name: the person's own folders translated, every
    // plugged-in drive as one entry, any other folder by its own name.
    function folderName(entry) {
        if (entry === "Drives") {
            return qsTr("Drives plugged into this PC");
        }
        if (entry.startsWith("/")) {
            return entry.replace(/\/+$/, "").split("/").pop() || entry;
        }
        return qsTr(entry);
    }

    UI.Dialog {
        id: foldersDialog
        title: qsTr("Folders Windows apps can see")
        text: qsTr("Windows apps can open and save files in these folders. A change applies the next time Windows starts.")

        property var chosen: []
        readonly property var named: ["Documents", "Downloads", "Pictures", "Desktop", "Music", "Videos"]
        onOpened: chosen = (page.options.folders || []).slice()

        function toggle(entry, on) {
            const list = chosen.filter(f => f !== entry);
            if (on) {
                list.push(entry);
            }
            chosen = list;
        }

        Repeater {
            model: [QT_TR_NOOP("Documents"), QT_TR_NOOP("Downloads"), QT_TR_NOOP("Pictures"), QT_TR_NOOP("Desktop"), QT_TR_NOOP("Music"), QT_TR_NOOP("Videos")]

            UI.CheckBox {
                required property string modelData
                text: qsTr(modelData)
                checked: foldersDialog.chosen.indexOf(modelData) >= 0
                onToggled: foldersDialog.toggle(modelData, checked)
            }
        }

        UI.CheckBox {
            text: qsTr("Drives plugged into this PC")
            checked: foldersDialog.chosen.indexOf("Drives") >= 0
            onToggled: foldersDialog.toggle("Drives", checked)
        }

        Repeater {
            model: foldersDialog.chosen.filter(f => f.startsWith("/"))

            RowLayout {
                id: customRow
                required property string modelData
                Layout.fillWidth: true
                spacing: 12

                UI.Label {
                    Layout.fillWidth: true
                    text: customRow.modelData
                    elide: Text.ElideMiddle
                }

                UI.Button {
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove %1").arg(page.folderName(customRow.modelData))
                    onClicked: foldersDialog.toggle(customRow.modelData, false)
                }
            }
        }

        UI.Button {
            text: qsTr("Add a folder")
            onClicked: addFolderDialog.open()
        }

        buttons: [
            UI.Button {
                text: qsTr("Cancel")
                onClicked: foldersDialog.close()
            },
            UI.Button {
                kind: "primary"
                text: qsTr("Save")
                onClicked: {
                    const list = foldersDialog.named.filter(f => foldersDialog.chosen.indexOf(f) >= 0)
                        .concat(foldersDialog.chosen.filter(f => foldersDialog.named.indexOf(f) < 0));
                    page.show(WindowsMode.setOption("folders", JSON.stringify(list)));
                    foldersDialog.close();
                }
            }
        ]
    }

    FolderDialog {
        id: addFolderDialog
        title: qsTr("Choose a folder for Windows apps")
        onAccepted: {
            const path = decodeURIComponent(selectedFolder.toString().replace(/^file:\/\//, ""));
            if (path && foldersDialog.chosen.indexOf(path) < 0) {
                foldersDialog.toggle(path, true);
            }
        }
    }

    // Read when it opens and dropped when it closes, so the password
    // isn't held in the page.
    UI.Dialog {
        id: passwordDialog
        title: qsTr("Windows password")
        text: secret.length > 0
            ? qsTr("The account is %1. Windows mode needs this password to sign in, so don't change it in Windows.").arg(account)
            : qsTr("The password isn't in your saved passwords, so there's nothing to show. Windows mode sets a new one the next time it starts.")

        readonly property string account: page.status.account || "wild"
        property string secret

        onOpened: secret = WindowsMode.windowsPassword(account)
        onClosed: secret = ""

        UI.TextField {
            visible: passwordDialog.secret.length > 0
            Layout.fillWidth: true
            text: passwordDialog.secret
            readOnly: true
            selectByMouse: true
            font.family: "monospace"
            Accessible.name: qsTr("Windows password")
        }

        buttons: [
            UI.Button {
                text: qsTr("Close")
                kind: passwordDialog.secret.length > 0 ? "secondary" : "primary"
                onClicked: passwordDialog.close()
            },
            UI.Button {
                visible: passwordDialog.secret.length > 0
                kind: "primary"
                text: qsTr("Copy")
                onClicked: {
                    WindowsMode.copySecret(passwordDialog.secret);
                    passwordDialog.close();
                }
            }
        ]
    }

    UI.Dialog {
        id: repairDialog
        title: qsTr("Repair Windows mode?")
        text: qsTr("Windows goes back to how it was when setup finished. Programs and settings changed in Windows since then are lost; your documents stay in your folders.")
        buttons: [
            UI.Button {
                text: qsTr("Cancel")
                onClicked: repairDialog.close()
            },
            UI.Button {
                kind: "primary"
                text: qsTr("Repair")
                onClicked: {
                    repairDialog.close();
                    page.show(WindowsMode.repair());
                }
            }
        ]
    }

    UI.Dialog {
        id: removeDialog
        title: qsTr("Remove Windows mode?")
        text: qsTr("Windows, its programs and their Start entries are deleted, which frees %1. Your documents stay in your folders.").arg(WindowsMode.size(page.status.diskBytes) || qsTr("the space they use"))
        buttons: [
            UI.Button {
                text: qsTr("Cancel")
                onClicked: removeDialog.close()
            },
            UI.Button {
                kind: "primary"
                danger: true
                text: qsTr("Remove")
                onClicked: {
                    removeDialog.close();
                    page.show("");
                    WindowsMode.remove();
                }
            }
        ]
    }

    Connections {
        target: WindowsMode
        function onRemoveDone(answer) {
            page.show(answer);
        }
    }
}
