pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Gaming > Anti-cheat (the Ac*.dc boards): whether this PC passes what Easy
// Anti-Cheat for Linux, version 2, checks before a game may start, and help
// with each thing that does not. Loomra OS signs the drivers built here
// itself; Secure Boot, IOMMU and the TPM are switches in the firmware, so
// for those the page shows what to look for and restarts straight into it.
//
// Every step opens inside this page and stacks in the breadcrumb, as
// Printers does: "guided" (Turn on for anti-cheat), "sign" (three steps),
// "secureboot", "iommu", "tpm" and "other" (drivers Loomra OS can't sign).
PageScroll {
    id: page

    property string view: ""
    property int signStep: 1
    property string code: ""
    property bool ownCode: false
    readonly property var subTitles: view === "guided" ? [qsTr("Turn on for anti-cheat")]
        : view === "sign" ? [nvidia ? qsTr("Sign the graphics driver") : qsTr("Sign the drivers built on this PC")]
        : view === "secureboot" ? [qsTr("Secure Boot")]
        : view === "iommu" ? [qsTr("IOMMU")]
        : view === "tpm" ? [qsTr("TPM 2.0")]
        : view === "other" ? [qsTr("Unsigned drivers")]
        : []

    // Firmware and blue screen words, bold as the boards set them. They
    // stay in English: that is how the screens show them.
    function bold(words) {
        return "<b>" + words + "</b>";
    }

    function back() {
        if (view.length > 0) {
            show("");
            return true;
        }
        return false;
    }

    function show(next) {
        view = next;
        notice.visible = false;
        contentY = 0;
        if (next === "" || next === "other") {
            AntiCheat.refresh();
        }
    }

    function startSigning() {
        page.code = AntiCheat.newCode();
        page.ownCode = false;
        page.signStep = AntiCheat.signedNotApproved ? 2 : 1;
        show("sign");
    }

    readonly property var found: AntiCheat.found
    readonly property string acState: AntiCheat.state
    readonly property string secureBoot: found.secure_boot || ""
    readonly property string tpm: found.tpm || ""
    readonly property string iommu: found.iommu || ""
    readonly property bool lockdownOn: found.lockdown === "on"
    // Older checks (before the start-up line was one) leave it out.
    readonly property string startup: found.startup || ""
    readonly property string service: found.service || ""
    readonly property bool serviceNeeded: service.length > 0 && service !== "installed"
    readonly property string watching: found.ptrace || ""
    readonly property bool nvidia: found.nvidia === true
    readonly property var others: found.unsigned || []
    readonly property bool intel: found.cpu !== "amd"
    readonly property bool bitlocker: found.bitlocker === true
    readonly property bool secureBootOff: secureBoot === "off" || secureBoot === "setup"
    // NVIDIA counts once, however many parts its driver has.
    readonly property int unsignedCount: {
        let count = 0;
        let nvidiaCounted = false;
        if (AntiCheat.needsSigning) {
            for (const driver of found.built || []) {
                if (driver.nvidia) {
                    if (!nvidiaCounted) {
                        nvidiaCounted = true;
                        ++count;
                    }
                } else if (!driver.covered || AntiCheat.signedNotApproved) {
                    ++count;
                }
            }
        }
        return count + others.length;
    }
    readonly property int firmwareFixes: (secureBootOff ? 1 : 0) + (iommu === "off" ? 1 : 0) + (tpm === "off" ? 1 : 0)
    readonly property bool guidable: AntiCheat.needsSigning || firmwareFixes > 0
    readonly property string codeText: AntiCheat.code.length === 8 ? AntiCheat.code.substring(0, 4) + " " + AntiCheat.code.substring(4) : AntiCheat.code
    readonly property string pageCodeText: page.code.length === 8 ? page.code.substring(0, 4) + " " + page.code.substring(4) : page.code

    // Back after a restart into the firmware: the steps again only if the
    // switch is still off, otherwise the page itself, which says how it went.
    property string resumeView: ""

    function settleResume() {
        if (resumeView.length === 0 || !AntiCheat.loaded || AntiCheat.checking) {
            return;
        }
        const stillOff = resumeView === "secureboot" ? secureBootOff : resumeView === "iommu" ? iommu === "off" : tpm === "off";
        if (stillOff) {
            view = resumeView;
        }
        resumeView = "";
    }

    Component.onCompleted: {
        const resume = AntiCheat.takeResume();
        if (resume === "secureboot" || resume === "iommu" || resume === "tpm") {
            resumeView = resume;
        }
        AntiCheat.refresh();
    }

    Connections {
        target: AntiCheat
        function onChanged() {
            page.settleResume();
        }
        function onFinished(what, ok) {
            if (!ok) {
                notice.show(what === "sign" ? qsTr("The drivers were not signed")
                    : what === "startup" ? qsTr("The start-up settings were not changed")
                    : what === "service" ? qsTr("Easy Anti-Cheat was not installed")
                    : what === "ptrace" ? qsTr("The setting was not changed")
                    : qsTr("The key was not queued"), AntiCheat.error, true);
                return;
            }
            if (what === "sign" && page.view === "sign") {
                page.signStep = 2;
            } else if (what === "enrol" && page.view === "sign") {
                page.signStep = 3;
            }
        }
    }

    Connections {
        target: System
        function onFirmwareRestartFailed(reason) {
            notice.show(qsTr("The PC did not restart"), reason, true);
        }
    }

    Notice {
        id: notice
        Layout.fillWidth: true
    }

    // The checks, as rows. Each takes its words from the state the page is
    // in: the boards say a little more or less about lockdown and drivers
    // depending on what else is on screen.
    function row(id) {
        const checking = page.acState === "checking";
        if (id === "secureboot") {
            return {
                id: id,
                title: qsTr("Secure Boot"),
                description: secureBoot === "legacy"
                    ? qsTr("Loomra OS was installed in legacy BIOS mode, which has no Secure Boot. The PC itself supports it.")
                    : qsTr("Only lets trusted software start the PC."),
                kind: checking ? "checking" : secureBoot === "on" ? "ok" : secureBoot === "legacy" ? "missing" : "fix",
                status: checking ? qsTr("Checking") : secureBoot === "on" ? qsTr("On") : secureBoot === "legacy" ? qsTr("Not with this install") : qsTr("Off"),
                fixable: secureBootOff && page.acState !== "cant" && page.acState !== "waiting",
                pass: secureBoot === "on"
            };
        }
        if (id === "tpm") {
            return {
                id: id,
                title: qsTr("TPM 2.0"),
                description: tpm === "missing"
                    ? qsTr("No TPM 2.0 chip was found. A few desktop motherboards take one as an add-on module. Laptops do not.")
                    : tpm === "off" && found.tpm_old === true
                    ? qsTr("This PC's TPM is the older version 1.2. Some firmware can switch it to 2.0. If yours cannot, these games will not start on this PC.")
                    : qsTr("A security chip that proves how the PC started."),
                kind: checking ? "checking" : tpm === "on" ? "ok" : tpm === "missing" ? "missing" : "fix",
                status: checking ? qsTr("Checking") : tpm === "on" ? qsTr("On") : tpm === "missing" ? qsTr("Not in this PC")
                    : found.tpm_old === true ? qsTr("Version 1.2") : qsTr("Off"),
                fixable: tpm === "off" && page.acState !== "cant" && page.acState !== "waiting",
                pass: tpm === "on"
            };
        }
        if (id === "iommu") {
            return {
                id: id,
                title: qsTr("IOMMU"),
                description: iommu === "missing" ? qsTr("This processor was made before IOMMU existed. Only a newer processor has it.")
                    : iommu === "kept_off" ? qsTr("Loomra OS keeps it off on this PC, because this model does not wake from sleep with it on.")
                    : qsTr("Stops devices reading memory they should not. Called VT-d on Intel and AMD-Vi on AMD."),
                kind: checking ? "checking" : iommu === "on" ? "ok" : iommu === "missing" ? "missing" : "fix",
                status: checking ? qsTr("Checking") : iommu === "on" ? qsTr("On") : iommu === "missing" ? qsTr("Not in this PC") : qsTr("Off"),
                fixable: iommu === "off" && page.acState !== "cant" && page.acState !== "waiting",
                pass: iommu === "on"
            };
        }
        if (id === "lockdown") {
            const follows = secureBoot !== "on";
            return {
                id: id,
                title: qsTr("Kernel lockdown"),
                description: checking || (!follows && lockdownOn)
                    ? qsTr("Stops the running system being changed. It turns on by itself with Secure Boot.")
                    : !follows ? qsTr("Secure Boot is on, but the start-up settings turn lockdown off.")
                    : page.acState === "needs" ? qsTr("Turns on by itself once Secure Boot is on. Nothing to do here.")
                    : qsTr("Turns on by itself once Secure Boot is on."),
                kind: checking ? "checking" : follows ? "follows" : lockdownOn ? "ok" : "fix",
                status: checking ? qsTr("Checking") : follows ? qsTr("Follows Secure Boot") : lockdownOn ? qsTr("On") : qsTr("Off"),
                fixable: false,
                pass: !follows && lockdownOn
            };
        }
        if (id === "ptrace") {
            return {
                id: id,
                title: qsTr("Game checks"),
                description: watching === "on" ? qsTr("Anti-cheat can look at the game it protects.")
                    : watching === "restart" ? qsTr("Set up. Restart the PC to finish.")
                    : qsTr("Loomra OS stops programs looking at each other, and anti-cheat has to look at the game. This lets a program look at the ones it started, as Debian and Ubuntu do."),
                kind: checking ? "checking" : watching === "on" ? "ok" : watching === "restart" ? "waiting" : "fix",
                status: checking ? qsTr("Checking") : watching === "on" ? qsTr("On") : watching === "restart" ? qsTr("After restart") : qsTr("Off"),
                accent: watching === "restart",
                fixable: !checking && watching === "off" && !AntiCheat.busy,
                pass: watching === "on"
            };
        }
        if (id === "service") {
            return {
                id: id,
                title: qsTr("Easy Anti-Cheat service"),
                description: service === "installed" ? qsTr("Installed from Epic, for every game that uses it.")
                    : service === "not_authorized" ? qsTr("Installed, but your account is not allowed to use it yet. Loomra OS can sort that.")
                    : qsTr("Games install this from Epic the first time they start. Without it they stop with an unexpected error. Loomra OS can install it now."),
                kind: checking ? "checking" : service === "installed" ? "ok" : "fix",
                status: checking ? qsTr("Checking") : service === "installed" ? qsTr("Installed") : service === "not_authorized" ? qsTr("Not allowed yet") : qsTr("Not installed"),
                fixable: !checking && serviceNeeded && !AntiCheat.busy,
                pass: service === "installed"
            };
        }
        if (id === "startup") {
            // Only to fix once everything else passes (AntiCheat::startupDue).
            const later = startup !== "on" && !AntiCheat.startupDue;
            return {
                id: id,
                title: qsTr("Start-up settings"),
                description: later ? qsTr("Loomra OS sets these up once everything above is done.")
                    : startup === "restart" ? qsTr("Set up. Restart the PC to finish.")
                    : qsTr("The settings Easy Anti-Cheat checks when the PC starts, as Epic sets them up for Debian."),
                kind: checking ? "checking" : startup === "on" ? "ok" : later ? "follows" : startup === "restart" ? "waiting" : "fix",
                status: checking ? qsTr("Checking") : startup === "on" ? qsTr("On") : later ? qsTr("Last step")
                    : startup === "restart" ? qsTr("After restart") : qsTr("Off"),
                accent: !later && startup === "restart",
                fixable: !checking && !later && startup === "off" && !AntiCheat.busy,
                pass: startup === "on"
            };
        }
        // Signed drivers.
        const waiting = page.acState === "waiting";
        const ok = !AntiCheat.needsSigning && others.length === 0;
        return {
            id: "drivers",
            title: qsTr("Signed drivers"),
            description: checking ? qsTr("Every driver has to be signed by someone the PC trusts.")
                : waiting ? ""
                : ok ? (nvidia ? qsTr("Every driver on this PC is signed, including the NVIDIA driver.") : qsTr("Every driver on this PC is signed."))
                : AntiCheat.needsSigning ? (nvidia ? qsTr("The NVIDIA driver on this PC is not signed yet. Do this one first.") : qsTr("Drivers built on this PC are not signed yet. Do this one first."))
                : qsTr("Some drivers added to this PC are not signed."),
            rich: waiting ? (AntiCheat.code.length > 0
                ? qsTr("After the restart, approve the key on the blue screen with your code: %1").arg("<b>" + page.codeText + "</b>")
                : qsTr("After the restart, approve the key on the blue screen with the code you chose.")) : "",
            kind: checking ? "checking" : waiting ? "waiting" : ok ? "ok" : "fix",
            status: checking ? qsTr("Checking") : waiting ? qsTr("After restart") : ok ? qsTr("All signed")
                : Format.count(page.unsignedCount, qsTr("1 not signed"), qsTr("%n not signed", "", page.unsignedCount)),
            accent: waiting,
            fixable: !checking && !waiting && !ok && page.acState !== "cant",
            pass: ok
        };
    }

    function fix(id) {
        if (id === "ptrace") {
            AntiCheat.allowWatching();
        } else if (id === "service") {
            AntiCheat.installService();
        } else if (id === "startup") {
            AntiCheat.setUpStartup();
        } else if (id === "drivers") {
            if (AntiCheat.needsSigning) {
                startSigning();
            } else {
                show("other");
            }
        } else {
            show(id);
        }
    }

    // Main view: what fails first (the driver before the firmware, as that
    // is the order to fix them in), then lockdown, then what passes. The
    // checking and ready states keep the order the checks are listed in.
    readonly property var mainRows: {
        const all = ["drivers", "secureboot", "tpm", "iommu"].concat(service ? ["service"] : []).concat(watching ? ["ptrace"] : []).map(id => row(id));
        const lockdown = row("lockdown");
        const start = startup ? [row("startup")] : [];
        if (acState === "checking" || acState === "ready") {
            return [row("secureboot"), row("tpm"), row("iommu"), lockdown, row("drivers")].concat(service ? [row("service")] : []).concat(watching ? [row("ptrace")] : []).concat(start);
        }
        if (acState === "legacy") {
            return [row("secureboot"), lockdown].concat(["tpm", "iommu", "drivers"].map(id => row(id)));
        }
        if (acState === "cant") {
            return [row("secureboot"), lockdown, row("drivers")];
        }
        // Lockdown sits between the two while it only follows Secure Boot,
        // and with the checks that pass or fail once Secure Boot is on.
        const failing = all.filter(r => !r.pass);
        const passing = all.filter(r => r.pass);
        // The start-up settings lead once they are the one thing left.
        const startFirst = start.length > 0 && start[0].kind !== "follows";
        if (lockdown.kind === "follows") {
            return startFirst ? start.concat(failing).concat([lockdown]).concat(passing) : failing.concat([lockdown]).concat(passing).concat(start);
        }
        const rest = lockdown.pass ? failing.concat(passing).concat([lockdown]) : failing.concat([lockdown]).concat(passing);
        return startFirst ? start.concat(rest) : rest.concat(start);
    }
    readonly property var missingRows: ["tpm", "iommu"].map(id => row(id)).filter(r => r.kind === "missing")

    function bannerTitle() {
        const n = AntiCheat.fixCount;
        return Format.count(n, qsTr("1 thing to fix before these games will start"), qsTr("%n things to fix before these games will start", "", n));
    }

    function bannerDescription() {
        // The graphics driver by name only when NVIDIA's is the one to sign.
        const graphics = nvidia && AntiCheat.needsSigning;
        const driver = AntiCheat.needsSigning || others.length > 0;
        const firmware = firmwareFixes + (iommu === "kept_off" ? 1 : 0);
        const watchNeeded = watching.length > 0 && watching !== "on";
        if (watchNeeded && !serviceNeeded && !driver && firmware === 0) {
            return watching === "restart" ? qsTr("Restart the PC to finish setting it up.")
                : qsTr("Loomra OS can change this setting for you. It takes a restart.");
        }
        if (serviceNeeded && (driver || firmware > 0)) {
            return qsTr("One is Easy Anti-Cheat's own service, which Loomra OS can install for you. The others are below.");
        }
        if (serviceNeeded) {
            return qsTr("Easy Anti-Cheat's own service is missing. Loomra OS can install it for you from Epic.");
        }
        if (!driver && firmware === 0 && startup === "restart") {
            return qsTr("The start-up settings are set up. Restart the PC to finish.");
        }
        if (!driver && firmware === 0 && startup === "off") {
            return qsTr("Loomra OS can change the start-up settings for you. It takes a restart.");
        }
        if (driver && firmware === 2) {
            return graphics ? qsTr("One is the graphics driver. Two are switches in your PC's firmware.")
                : qsTr("One is a driver on this PC. Two are switches in your PC's firmware.");
        }
        if (driver && firmware === 3) {
            return graphics ? qsTr("One is the graphics driver. Three are switches in your PC's firmware.")
                : qsTr("One is a driver on this PC. Three are switches in your PC's firmware.");
        }
        if (driver && firmware === 1) {
            return graphics ? qsTr("One is the graphics driver. The other is a switch in your PC's firmware.")
                : qsTr("One is a driver on this PC. The other is a switch in your PC's firmware.");
        }
        if (driver) {
            return graphics ? qsTr("The graphics driver needs signing.") : qsTr("A driver on this PC is not signed.");
        }
        if (firmware === 2) {
            return qsTr("Both are switches in your PC's firmware, and one visit sorts them.");
        }
        if (firmware === 3) {
            return qsTr("All three are switches in your PC's firmware, and one visit sorts them.");
        }
        return qsTr("It is a switch in your PC's firmware.");
    }

    // For "Copy what was found": the checks in plain words, for a forum
    // post or a message to whoever helps.
    function summary() {
        const lines = [qsTr("Anti-cheat checks on this PC")];
        for (const r of [row("secureboot"), row("tpm"), row("iommu"), row("lockdown"), row("drivers"), row("service"), row("ptrace"), row("startup")]) {
            lines.push(r.title + ": " + r.status);
        }
        for (const driver of others) {
            lines.push(qsTr("Unsigned driver: %1").arg(driver.name));
        }
        lines.push(qsTr("Processor: %1").arg(found.cpu || ""));
        lines.push(qsTr("Kernel: %1").arg(found.kernel || ""));
        return lines.join("\n");
    }

    // ---- Main view ----

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.view === ""
        spacing: 14

        AcNotice {
            visible: AntiCheat.approved && page.acState !== "checking"
            tone: "success"
            lead: page.nvidia ? qsTr("The graphics driver is signed.") : qsTr("The drivers built on this PC are signed.")
            text: page.nvidia ? qsTr("Your key was approved and the NVIDIA driver now loads with Secure Boot.")
                : qsTr("Your key was approved, so they load with Secure Boot.")
        }

        AcNotice {
            visible: AntiCheat.skipped && page.acState !== "checking"
            tone: "warning"
            lead: qsTr("The key was not approved.")
            text: qsTr("The blue screen was skipped or timed out, so nothing has changed.")
            buttonText: qsTr("Try again")
            onLinkClicked: {
                AntiCheat.dismissResult();
                page.startSigning();
            }
        }

        AcBanner {
            kind: page.acState === "checking" ? "checking"
                : page.acState === "ready" ? "ok"
                : page.acState === "waiting" ? "waiting"
                : page.acState === "cant" || page.acState === "legacy" ? "cant"
                : "fix"
            title: page.acState === "checking" ? qsTr("Checking your PC")
                : page.acState === "ready" ? qsTr("Your PC can run games with Easy Anti-Cheat")
                : page.acState === "waiting" ? (page.nvidia ? qsTr("Restart to finish signing the graphics driver") : qsTr("Restart to finish signing the drivers built on this PC"))
                : page.acState === "cant" ? qsTr("This PC can't run games with Easy Anti-Cheat")
                : page.acState === "legacy" ? qsTr("Loomra OS would need installing again to run these games")
                : page.bannerTitle()
            description: page.acState === "checking" ? qsTr("Looking at how this PC starts up. This takes a few seconds.")
                : page.acState === "ready" ? qsTr("All five checks pass. There is nothing else to do.")
                : page.acState === "waiting" ? qsTr("A blue screen appears at start-up. Choose Enroll MOK and type your code. Then Loomra OS starts as usual.")
                : page.acState === "cant" ? qsTr("It is missing hardware these games need. Nothing in settings can change that.")
                : page.acState === "legacy" ? qsTr("Your PC is up to it. Loomra OS was installed the older way, called legacy BIOS, and that way has no Secure Boot.")
                : page.bannerDescription()

            UI.Button {
                visible: page.acState === "ready" || page.acState === "cant" || page.acState === "legacy"
                implicitHeight: 32
                text: qsTr("Check again")
                enabled: !AntiCheat.checking
                onClicked: AntiCheat.refresh()
            }

            UI.Button {
                visible: page.acState === "waiting"
                implicitHeight: 32
                text: qsTr("Later")
                onClicked: Navigator.open("gaming")
            }

            Item {
                visible: page.acState === "waiting"
                width: 8
                height: 1
            }

            UI.Button {
                visible: page.acState === "waiting"
                implicitHeight: 32
                kind: "primary"
                text: qsTr("Restart now")
                onClicked: Graphics.restart()
            }

            UI.Button {
                visible: page.acState === "needs" && page.guidable
                implicitHeight: 32
                kind: "primary"
                text: qsTr("Turn on for anti-cheat")
                onClicked: page.show("guided")
            }
        }

        SectionTitle {
            visible: page.acState === "cant"
            Layout.topMargin: 6
            text: qsTr("What this PC is missing")
        }

        UI.Card {
            Layout.fillWidth: true
            visible: page.acState === "cant"

            Column {
                width: parent.width

                Repeater {
                    model: page.acState === "cant" ? page.missingRows : []

                    AcRow {
                        required property var modelData
                        title: modelData.title
                        description: modelData.description
                        kind: modelData.kind
                        status: modelData.status
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            visible: page.acState === "cant"

            SectionTitle {
                Layout.fillWidth: true
                text: qsTr("The other checks")
            }

            UI.LinkButton {
                id: copyLink
                property bool copied: false
                text: copied ? qsTr("Copied") : qsTr("Copy what was found")
                onClicked: {
                    AntiCheat.copy(page.summary());
                    copied = true;
                    copiedTimer.restart();
                }
            }

            Timer {
                id: copiedTimer
                interval: 2000
                onTriggered: copyLink.copied = false
            }
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: page.mainRows

                    AcRow {
                        required property var modelData
                        title: modelData.title
                        description: modelData.description
                        richDescription: modelData.rich || ""
                        kind: modelData.kind
                        status: modelData.status
                        accentStatus: modelData.accent === true
                        fixable: modelData.fixable
                        onFix: page.fix(modelData.id)
                    }
                }
            }
        }

        // Legacy BIOS: what reinstalling takes (AcCantLegacy.dc).
        UI.Card {
            Layout.fillWidth: true
            visible: page.acState === "legacy"
            padding: 20

            ColumnLayout {
                width: parent.width
                spacing: 12

                AcSteps {
                    Layout.fillWidth: true
                    title: qsTr("If you want to change it")
                    lines: [
                        qsTr("Back up your files. Backup can do this to another drive."),
                        qsTr("In your PC's firmware settings, set the boot mode to %1 and turn %2 or %3 off.").arg(page.bold("UEFI")).arg(page.bold("CSM")).arg(page.bold("Legacy boot")),
                        qsTr("Install Loomra OS again from the USB stick, then come back to this page.")
                    ]
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    AcInfoLine {
                        text: qsTr("Nothing else about Loomra OS needs this. It is only for these games.")
                    }

                    UI.Button {
                        implicitHeight: 32
                        text: qsTr("Open Backup")
                        onClicked: Recovery.openBackup()
                    }
                }
            }
        }

        AcInfoLine {
            visible: page.acState !== "legacy"
            text: page.acState === "cant"
                ? qsTr("This is a rule of the anti-cheat, not of Loomra OS. Everything else works as normal, and so do games that use other anti-cheat or none.")
                : page.acState === "waiting" && page.secureBootOff && page.iommu === "off" ? qsTr("Secure Boot and IOMMU are next, once the driver is signed.")
                : page.acState === "waiting" && page.secureBootOff ? qsTr("Secure Boot is next, once the driver is signed.")
                : page.acState === "waiting" && page.iommu === "off" ? qsTr("IOMMU is next, once the driver is signed.")
                : qsTr("Used by games with Easy Anti-Cheat for Linux, version 2. Turning these on changes nothing else about how your PC runs.")
        }
    }

    // ---- Turn on for anti-cheat (AcGuided.dc) ----

    ColumnLayout {
        id: guided
        Layout.fillWidth: true
        visible: page.view === "guided"
        spacing: 14

        readonly property var steps: {
            const out = [];
            if (AntiCheat.needsSigning) {
                out.push({ id: "sign", title: page.nvidia ? qsTr("Sign the graphics driver") : qsTr("Sign the drivers built on this PC"),
                           description: qsTr("Pick a code, restart, and approve it on a blue screen.") });
            }
            if (page.firmwareFixes > 0) {
                const sb = page.secureBootOff, io = page.iommu === "off", tpm = page.tpm === "off";
                out.push({ id: "firmware",
                           title: tpm ? qsTr("Turn on the switches in your PC's firmware")
                               : sb && io ? qsTr("Turn on Secure Boot and IOMMU")
                               : sb ? qsTr("Turn on Secure Boot") : qsTr("Turn on IOMMU"),
                           description: qsTr("One visit to your PC's firmware settings, with the steps to follow.") });
            }
            for (let i = 0; i < out.length; ++i) {
                out[i].restart = i === 0 ? qsTr("First restart") : qsTr("Second restart");
            }
            out.push({ id: "check", title: qsTr("Check"), description: qsTr("Loomra OS looks again and tells you the games will start."), restart: "" });
            return out;
        }
        readonly property int firmwareStep: steps.findIndex(s => s.id === "firmware") + 1

        AcBackLink {
            Layout.bottomMargin: -6
            onClicked: page.show("")
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            text: guided.steps.length > 2
                ? qsTr("Loomra OS does these in the order that keeps your screen working. There are two restarts, and it brings you back here after each.")
                : qsTr("Loomra OS does this in the order that keeps your screen working. There is one restart, and it brings you back here after it.")
            size: 13.5
            lineHeight: 1.2
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: guided.steps

                    UI.SettingRow {
                        id: stepRow
                        required property var modelData
                        required property int index
                        minHeight: 68
                        title: modelData.title
                        description: modelData.description
                        status: modelData.restart
                        statusColor: UI.Style.inkMuted
                        leading: Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            height: 28
                            radius: 14
                            color: stepRow.index === 0 ? UI.Style.accent : "transparent"
                            border.width: stepRow.index === 0 ? 0 : 1.5
                            border.color: stepColours.ring

                            AcPalette {
                                id: stepColours
                            }

                            UI.Label {
                                anchors.centerIn: parent
                                text: stepRow.index + 1
                                size: 13
                                font.weight: UI.Style.weightSemiBold
                                color: stepRow.index === 0 ? stepColours.onFill : UI.Style.inkMuted
                            }
                        }
                    }
                }
            }
        }

        AcNotice {
            visible: page.bitlocker && guided.firmwareStep > 0
            tone: "info"
            text: qsTr("Windows on this PC uses BitLocker. It may ask for its recovery key once after step %1.").arg(guided.firmwareStep)
            linkText: qsTr("How to find it")
            onLinkClicked: Qt.openUrlExternally("https://aka.ms/myrecoverykey")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            UI.Button {
                implicitHeight: 32
                text: qsTr("Not now")
                onClicked: page.show("")
            }

            UI.Button {
                implicitHeight: 32
                kind: "primary"
                text: qsTr("Start")
                onClicked: {
                    if (AntiCheat.needsSigning) {
                        page.startSigning();
                    } else {
                        // IOMMU's steps lead on to Secure Boot's for the
                        // same visit (AcIommu.dc); Secure Boot's do not
                        // lead back.
                        page.show(page.iommu === "off" ? "iommu" : page.secureBootOff ? "secureboot" : "tpm");
                    }
                }
            }
        }
    }

    // ---- Sign the graphics driver (AcSign1.dc to AcSign3.dc) ----

    ColumnLayout {
        id: sign
        Layout.fillWidth: true
        visible: page.view === "sign"
        spacing: 14

        AcBackLink {
            Layout.bottomMargin: -6
            onClicked: page.show("")
        }

        AcStepper {
            current: page.signStep
            names: [qsTr("Set up signing"), qsTr("Your code"), qsTr("The blue screen")]
        }

        // Step 1: the key and the rebuild.
        UI.Card {
            Layout.fillWidth: true
            visible: page.signStep === 1
            padding: 20

            ColumnLayout {
                width: parent.width
                spacing: 12

                UI.Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 640
                    text: page.nvidia ? qsTr("Secure Boot only loads drivers it trusts. Loomra OS can sign the NVIDIA driver with a key made for this PC.")
                        : qsTr("Secure Boot only loads drivers it trusts. Loomra OS can sign the drivers built on this PC with a key made for it.")
                    size: 14
                    lineHeight: 1.2
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                UI.Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 640
                    text: qsTr("You approve that key once, on a blue screen that appears the next time the PC starts. The next two steps get you ready for it.")
                    size: 13.5
                    lineHeight: 1.2
                    color: UI.Style.inkMuted
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: AntiCheat.busy
                    spacing: 8

                    UI.Label {
                        Layout.fillWidth: true
                        text: AntiCheat.step
                        size: 13
                        wrapMode: Text.Wrap
                    }

                    UI.ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: true
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    PathIcon {
                        name: "lock-round"
                        size: 14
                        strokeWidth: 2
                        color: UI.Style.iconMuted
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        text: qsTr("Asks for your password")
                        size: 13
                        color: UI.Style.inkMuted
                    }

                    UI.Button {
                        implicitHeight: 32
                        kind: "primary"
                        text: qsTr("Set up signing")
                        busy: AntiCheat.busy
                        enabled: !AntiCheat.busy
                        onClicked: AntiCheat.sign()
                    }
                }
            }
        }

        SectionTitle {
            visible: page.signStep === 1 && page.nvidia
            Layout.topMargin: 4
            text: qsTr("Or skip signing")
        }

        UI.Card {
            Layout.fillWidth: true
            visible: page.signStep === 1 && page.nvidia

            UI.SettingRow {
                width: parent.width
                leading: PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "monitor-round"
                    size: 20
                    strokeWidth: 1.8
                    color: UI.Style.ink
                }
                title: qsTr("Use the open driver instead")
                description: qsTr("It is already signed, so there is nothing to approve. Games run slower on it.")

                UI.LinkButton {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Graphics driver")
                    onClicked: Navigator.open("graphicsdriver")
                }
            }
        }

        // Step 2: the code.
        UI.Card {
            Layout.fillWidth: true
            visible: page.signStep === 2
            padding: 20

            ColumnLayout {
                width: parent.width
                spacing: 12

                UI.Label {
                    text: qsTr("Your one-time code")
                    size: 14.5
                    font.weight: UI.Style.weightSemiBold
                    Accessible.role: Accessible.Heading
                }

                AcCodeBoxes {
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    visible: page.code.length === 8
                    code: page.code
                }

                UI.TextField {
                    id: ownField
                    Layout.preferredWidth: 260
                    visible: page.ownCode
                    placeholderText: qsTr("Eight digits")
                    accessibleName: qsTr("Your own code")
                    inputMethodHints: Qt.ImhDigitsOnly
                    maximumLength: 8
                    validator: RegularExpressionValidator { regularExpression: /[0-9]{0,8}/ }
                    onTextEdited: {
                        if (text.length === 8) {
                            page.code = text;
                        }
                    }
                }

                UI.Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 640
                    text: qsTr("Write it down or take a photo. You will type it on the blue screen, where nothing shows as you type.")
                    size: 13.5
                    lineHeight: 1.2
                    color: UI.Style.inkMuted
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                UI.Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 640
                    text: qsTr("It works once. After the restart Loomra OS forgets it.")
                    size: 13
                    lineHeight: 1.2
                    color: UI.Style.inkMuted
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: AntiCheat.busy
                    spacing: 8

                    UI.Label {
                        Layout.fillWidth: true
                        text: AntiCheat.step
                        size: 13
                        wrapMode: Text.Wrap
                    }

                    UI.ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: true
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    spacing: 10

                    UI.LinkButton {
                        visible: !page.ownCode
                        text: qsTr("Choose my own code")
                        onClicked: {
                            page.ownCode = true;
                            ownField.text = "";
                            ownField.forceActiveFocus();
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    UI.Button {
                        implicitHeight: 32
                        text: qsTr("Back")
                        enabled: !AntiCheat.busy
                        onClicked: {
                            if (AntiCheat.signedNotApproved) {
                                page.show("");
                            } else {
                                page.signStep = 1;
                            }
                        }
                    }

                    UI.Button {
                        implicitHeight: 32
                        kind: "primary"
                        text: qsTr("Next")
                        busy: AntiCheat.busy
                        enabled: !AntiCheat.busy && page.code.length === 8 && (!page.ownCode || ownField.text.length === 8)
                        onClicked: AntiCheat.enrol(page.code)
                    }
                }
            }
        }

        // Step 3: what to do on the blue screen.
        UI.Card {
            Layout.fillWidth: true
            visible: page.signStep === 3
            padding: 20

            RowLayout {
                width: parent.width
                spacing: 24

                AcSteps {
                    id: blueSteps
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    title: qsTr("What to do on the blue screen")
                    lines: [
                        qsTr("When the blue screen appears, %1. It waits 10 seconds, then carries on without you.").arg(page.bold(qsTr("press any key"))),
                        qsTr("Choose %1, then %2, then %3.").arg(page.bold("Enroll MOK")).arg(page.bold("Continue")).arg(page.bold("Yes")),
                        qsTr("Type your code, %1, and press Enter. Nothing shows as you type.").arg(page.bold(page.pageCodeText)),
                        qsTr("Choose %1. Loomra OS then starts as usual.").arg(page.bold("Reboot"))
                    ]
                    note: qsTr("Use the arrow keys and Enter. The mouse does not work there. Take a photo of this page first.")
                }

                AcBlueScreen {}
            }
        }

        AcNotice {
            visible: page.signStep === 3
            tone: "info"
            text: qsTr("If you miss it, nothing breaks. Loomra OS starts as normal and you can try again from here.")
        }

        RowLayout {
            Layout.fillWidth: true
            visible: page.signStep === 3
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            UI.Button {
                implicitHeight: 32
                text: qsTr("Back")
                onClicked: page.signStep = 2
            }

            UI.Button {
                implicitHeight: 32
                text: qsTr("Restart later")
                onClicked: page.show("")
            }

            UI.Button {
                implicitHeight: 32
                kind: "primary"
                text: qsTr("Restart now")
                onClicked: Graphics.restart()
            }
        }
    }

    // ---- Secure Boot, IOMMU and TPM (AcSecureBoot.dc, AcIommu.dc, AcTpm.dc) ----

    ColumnLayout {
        id: firmware
        Layout.fillWidth: true
        visible: page.view === "secureboot" || page.view === "iommu" || page.view === "tpm"
        spacing: 14

        readonly property bool canRestartThere: System.canRestartToFirmware()

        AcBackLink {
            Layout.bottomMargin: -6
            onClicked: page.show("")
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            text: page.view === "tpm" ? qsTr("This PC has a TPM 2.0 chip, but it is turned off in the firmware, the settings screen that comes before Loomra OS. Loomra OS can restart straight into it.")
                : page.view === "iommu" ? qsTr("IOMMU is a switch in your PC's firmware, the settings screen that comes before Loomra OS. Loomra OS can restart straight into it.")
                : qsTr("Secure Boot is a switch in your PC's firmware, the settings screen that comes before Loomra OS. Loomra OS can restart straight into it.")
            size: 13.5
            lineHeight: 1.2
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Card {
            Layout.fillWidth: true
            padding: 20

            RowLayout {
                width: parent.width
                spacing: 24

                AcSteps {
                    id: firmwareSteps
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    title: qsTr("What to look for")
                    lines: page.view === "tpm" ? [
                        qsTr("Open the %1 or %2 tab.").arg(page.bold("Security")).arg(page.bold("Advanced")),
                        page.intel ? qsTr("This PC has an Intel processor, so find %1. It may be under %2.").arg(page.bold("Intel PTT")).arg(page.bold("Security device support"))
                            : qsTr("This PC has an AMD processor, so find %1 or %2.").arg(page.bold("AMD fTPM")).arg(page.bold("Firmware TPM")),
                        qsTr("Set it to %1.").arg(page.bold("Enabled")),
                        qsTr("%1. On most PCs that is F10.").arg(page.bold("Save and exit"))
                    ] : page.view === "iommu" ? [
                        qsTr("Open the %1 or %2 tab.").arg(page.bold("Advanced")).arg(page.bold("Chipset")),
                        page.intel ? qsTr("This PC has an Intel processor, so find %1.").arg(page.bold("Intel VT-d"))
                            : qsTr("This PC has an AMD processor, so find %1 or %2.").arg(page.bold("IOMMU")).arg(page.bold("AMD-Vi")),
                        qsTr("Set it to %1.").arg(page.bold("Enabled")),
                        qsTr("%1. On most PCs that is F10.").arg(page.bold("Save and exit"))
                    ] : [
                        qsTr("Open the %1 or %2 tab.").arg(page.bold("Boot")).arg(page.bold("Security")),
                        qsTr("Find %1 and set it to %2.").arg(page.bold("Secure Boot")).arg(page.bold("Enabled")),
                        qsTr("If it asks, choose %1.").arg(page.bold("Restore factory keys")),
                        qsTr("If you see %1 or %2, set it to %3 too. Loomra OS needs it to start.").arg(page.bold("Microsoft UEFI CA")).arg(page.bold("Third Party CA")).arg(page.bold("Enabled")),
                        qsTr("%1. On most PCs that is F10.").arg(page.bold("Save and exit"))
                    ]
                    note: qsTr("Every make of PC words this a little differently. Take a photo of these steps before you restart.")
                }

                AcFirmwarePicture {
                    tab: page.view === "iommu" ? "Advanced" : "Security"
                    highlight: page.view === "secureboot" ? 1 : 2
                    rows: page.view === "tpm" ? [
                        { name: "Administrator password", value: "Not set" },
                        { name: "Security device support", value: "[Enabled]" },
                        page.intel ? { name: "Intel PTT", value: "[Enabled]" } : { name: "AMD fTPM", value: "[Enabled]" },
                        { name: "Secure Boot", value: "[Disabled]" },
                        { name: "Clear security chip", value: "" }
                    ] : page.view === "iommu" ? [
                        { name: "CPU configuration", value: "" },
                        page.intel ? { name: "Intel Virtualization", value: "[Enabled]" } : { name: "SVM Mode", value: "[Enabled]" },
                        page.intel ? { name: "Intel VT-d", value: "[Enabled]" } : { name: "IOMMU", value: "[Enabled]" },
                        { name: "Above 4G decoding", value: "[Enabled]" },
                        { name: "USB configuration", value: "" }
                    ] : [
                        { name: "Administrator password", value: "Not set" },
                        { name: "Secure Boot", value: "[Enabled]" },
                        { name: "Secure Boot mode", value: "Standard" },
                        { name: "Restore factory keys", value: "" },
                        { name: "TPM device", value: "[On]" }
                    ]
                }
            }
        }

        // The other maker's words, for anyone whose firmware does not
        // match what the processor suggests.
        UI.Card {
            Layout.fillWidth: true
            visible: page.view === "iommu" || page.view === "tpm"
            padding: 20

            ColumnLayout {
                width: parent.width
                spacing: 10

                UI.Label {
                    text: page.intel ? qsTr("On an AMD PC") : qsTr("On an Intel PC")
                    size: 13.5
                    font.weight: UI.Style.weightSemiBold
                }

                UI.Label {
                    Layout.fillWidth: true
                    textFormat: Text.StyledText
                    text: page.view === "tpm"
                        ? (page.intel ? qsTr("Look for %1 or %2.").arg(page.bold("AMD fTPM")).arg(page.bold("Firmware TPM"))
                                      : qsTr("Look for %1.").arg(page.bold("Intel PTT")))
                        : (page.intel ? qsTr("Look for %1 or %2. It is sometimes on the same page as %3.").arg(page.bold("IOMMU")).arg(page.bold("AMD-Vi")).arg(page.bold("SVM"))
                                      : qsTr("Look for %1.").arg(page.bold("Intel VT-d")))
                    size: 13.5
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }
            }
        }

        AcNotice {
            visible: page.view === "secureboot" && AntiCheat.needsSigning && page.nvidia
            tone: "warning"
            lead: qsTr("Sign the graphics driver first.")
            text: qsTr("With Secure Boot on and the NVIDIA driver unsigned, the screen falls back to the basic driver.")
            linkText: qsTr("Sign the driver")
            onLinkClicked: page.startSigning()
        }

        AcNotice {
            visible: page.view === "secureboot" && AntiCheat.needsSigning && !page.nvidia
            tone: "warning"
            lead: qsTr("Sign the drivers built on this PC first.")
            text: qsTr("With Secure Boot on, drivers that are not signed do not load.")
            linkText: qsTr("Sign the drivers")
            onLinkClicked: page.startSigning()
        }

        AcNotice {
            visible: page.view === "secureboot" && page.secureBoot === "setup"
            tone: "warning"
            iconName: "key-round"
            lead: qsTr("This PC has no Secure Boot keys yet.")
            text: qsTr("Choose Restore factory keys before turning Secure Boot on, or it will not switch on.")
        }

        AcNotice {
            visible: page.view === "secureboot" && page.bitlocker
            tone: "info"
            text: qsTr("Windows on this PC uses BitLocker. After this change, Windows may ask for its recovery key once.")
            linkText: qsTr("How to find it")
            onLinkClicked: Qt.openUrlExternally("https://aka.ms/myrecoverykey")
        }

        AcNotice {
            visible: page.view === "iommu" && page.secureBootOff
            tone: "info"
            text: qsTr("Secure Boot is off too. You can turn both on in the same visit.")
            linkText: qsTr("Show the Secure Boot steps")
            onLinkClicked: page.show("secureboot")
        }

        AcNotice {
            visible: page.view === "tpm"
            tone: "warning"
            lead: qsTr("Do not choose Clear.")
            text: qsTr("Clearing the security chip can lock an encrypted disk. Only turn it on.")
        }

        AcInfoLine {
            visible: !firmware.canRestartThere
            text: qsTr("This PC can't restart straight into its firmware settings. As it starts, press the key it shows for setup, often F2, F10 or Delete.")
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 10

            UI.CheckBox {
                id: showAgain
                checked: true
                text: qsTr("Show these steps again after the restart")
            }

            Item {
                Layout.fillWidth: true
            }

            UI.Button {
                implicitHeight: 32
                text: qsTr("Do it later")
                onClicked: page.show("")
            }

            UI.Button {
                implicitHeight: 32
                kind: "primary"
                text: firmware.canRestartThere ? qsTr("Restart into firmware settings") : qsTr("Restart now")
                onClicked: {
                    if (showAgain.checked) {
                        AntiCheat.resumeAfterRestart(page.view);
                    } else {
                        AntiCheat.cancelResume();
                    }
                    if (firmware.canRestartThere) {
                        System.restartToFirmware();
                    } else {
                        Graphics.restart();
                    }
                }
            }
        }
    }

    // ---- Unsigned drivers (AcOther.dc) ----

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.view === "other"
        spacing: 14

        AcBackLink {
            Layout.bottomMargin: -6
            onClicked: page.show("")
        }

        UI.Label {
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            text: qsTr("These drivers are not signed, and they did not come with Loomra OS. Games with Easy Anti-Cheat will not start while any of them is loaded.")
            size: 13.5
            lineHeight: 1.2
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Card {
            Layout.fillWidth: true
            visible: page.others.length > 0

            Column {
                width: parent.width

                Repeater {
                    model: page.others

                    UI.SettingRow {
                        id: otherRow
                        required property var modelData
                        leading: PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: otherRow.modelData.kind === "camera" ? "video-round"
                                : otherRow.modelData.kind === "vm" ? "box"
                                : otherRow.modelData.kind === "wifi" ? "usb-round"
                                : "chip"
                            size: 20
                            strokeWidth: 1.8
                            color: UI.Style.ink
                        }
                        title: modelData.name
                        description: modelData.kind === "camera" ? qsTr("A virtual camera, added by a screen recording app.")
                            : modelData.kind === "vm" && modelData.name.startsWith("vbox") ? qsTr("Runs virtual machines for VirtualBox.")
                            : modelData.kind === "vm" ? qsTr("Runs virtual machines.")
                            : modelData.kind === "wifi" ? qsTr("A driver for a Wi-Fi adapter.")
                            : qsTr("A driver added to this PC.")
                        status: qsTr("Loaded")
                        statusColor: otherColours.amberText

                        AcPalette {
                            id: otherColours
                        }

                        UI.LinkButton {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("How to remove")
                            onClicked: {
                                removeDialog.driver = otherRow.modelData.name;
                                removeDialog.packageName = otherRow.modelData.package || "";
                                removeDialog.open();
                            }
                        }
                    }
                }
            }
        }

        AcNotice {
            tone: "info"
            text: page.others.length > 0
                ? qsTr("Loomra OS can't sign these for you. Remove the ones you do not need, or ask whoever makes them for a signed version.")
                : qsTr("Every driver loaded now is signed.")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            UI.Button {
                implicitHeight: 32
                text: qsTr("Check again")
                enabled: !AntiCheat.checking
                onClicked: AntiCheat.refresh()
            }
        }
    }

    UI.Dialog {
        id: removeDialog
        property string driver
        property string packageName
        title: qsTr("Removing %1").arg(driver)
        text: packageName.length > 0
            ? qsTr("%1 came with the package %2. Uninstall the app that added it, in Installed apps, and it goes too.").arg(driver).arg(packageName)
            : qsTr("%1 was not installed from a package, so it has to be removed the way it was added.").arg(driver)
        buttons: [
            UI.Button {
                visible: removeDialog.packageName.length > 0
                text: qsTr("Open Installed apps")
                kind: "primary"
                onClicked: {
                    removeDialog.close();
                    Navigator.open("installedapps");
                }
            },
            UI.Button {
                text: qsTr("Close")
                onClicked: removeDialog.close()
            }
        ]
    }
}
