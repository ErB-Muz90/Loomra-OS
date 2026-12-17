import QtQuick
import org.kde.plasma.private.battery
import org.kde.plasma.private.brightnesscontrolplugin
import org.kde.plasma.private.batterymonitor as BatteryMonitor

// Battery state from Plasma's battery model and screen brightness and night
// light from powerdevil and KWin, through the plugins the stock Power and
// Brightness applets use.
Item {
    id: power

    readonly property bool hasBattery: battery.hasInternalBatteries && battery.hasCumulative
    readonly property int percent: battery.percent
    readonly property bool pluggedIn: battery.pluggedIn
    readonly property bool charging: battery.state === BatteryControlModel.Charging
    readonly property bool fullyCharged: battery.pluggedIn && battery.state === BatteryControlModel.FullyCharged
    readonly property bool notCharging: battery.pluggedIn && battery.state === BatteryControlModel.NoCharge
    readonly property real remainingMsec: battery.smoothedRemainingMsec

    // Every screen Plasma's brightness service can dim: a laptop's own panel
    // through its backlight, and external monitors over DDC/CI (through KWin,
    // which also dims HDR screens itself). A monitor with DDC/CI switched
    // off in its own menu is not listed, so it gets no slider. The built-in
    // panel comes first.
    property var screens: []
    readonly property bool brightnessAvailable: screenBrightness.isBrightnessAvailable && screens.length > 0
    readonly property QtObject primaryDisplay: screens.length > 0 ? screens[0] : null
    readonly property int brightnessPercent: primaryDisplay ? primaryDisplay.percent : 0

    readonly property bool nightLightAvailable: nightLight.available
    readonly property bool nightLightEnabled: nightLight.enabled
    readonly property bool nightLightInhibited: nightLight.inhibited
    // KWin counts a schedule as running all day long, so this only says
    // night light is on and not paused.
    readonly property bool nightLightRunning: nightLight.running
    // Whether the screen is warmer right now: at night, all the time, or by
    // day too when a day colour is set (KWin's DayTemperature below 6500K).
    readonly property bool nightLightWarm: nightLight.running && !nightLight.inhibited
        && !(nightLight.daylight && nightLight.targetTemperature >= 6500)
    readonly property bool nightLightInhibitedHere: nightLight.inhibitedFromApplet
    readonly property int nightLightMode: nightLight.mode

    BatteryControlModel { id: battery }


    // Power mode, from power-profiles-daemon through Plasma's own control:
    // "power-saver", "balanced" and "performance".
    BatteryMonitor.PowerProfilesControl {
        id: profiles
    }

    readonly property bool powerModesAvailable: profiles.isPowerProfileDaemonInstalled && profiles.profiles.length > 0
    readonly property var powerModes: profiles.profiles
    readonly property string powerMode: profiles.activeProfile

    function setPowerMode(mode: string): void {
        profiles.isSilent = true;
        profiles.setProfile(mode);
    }

    ScreenBrightnessControl {
        id: screenBrightness
        // Every change shows the on-screen display, from the sliders too,
        // as a volume change does.
        isSilent: false
    }

    NightLightControl { id: nightLight }

    // Keep awake holds powerdevil's manual block, the same one the stock
    // Power applet's "Manually block sleep" sets, so the screen stays on and
    // the computer does not sleep until it is released or the shell exits.
    BatteryMonitor.InhibitionControl { id: inhibition }

    readonly property bool keepingAwake: inhibition.isManuallyInhibited

    function setKeepAwake(on: bool): void {
        if (on && !inhibition.isManuallyInhibited) {
            inhibition.inhibit(qsTr("Keep awake is on in quick settings"));
        } else if (!on && inhibition.isManuallyInhibited) {
            inhibition.uninhibit();
        }
    }

    Instantiator {
        id: displays
        model: screenBrightness.displays
        delegate: QtObject {
            required property string displayName
            required property string label
            required property bool isInternal
            required property int brightness
            required property int maxBrightness
            readonly property int percent: maxBrightness > 0 ? Math.round(brightness / maxBrightness * 100) : 0
        }
        onObjectAdded: power.screens = power.collectScreens()
        onObjectRemoved: power.screens = power.collectScreens()
    }

    function collectScreens(): var {
        const list = [];
        for (let i = 0; i < displays.count; ++i) {
            const screen = displays.objectAt(i);
            if (screen) {
                list.push(screen);
            }
        }
        return list.sort((a, b) => Number(b.isInternal) - Number(a.isInternal));
    }

    // Monitors answer DDC/CI slowly (50 to 100 ms a command, and some get
    // confused when hurried), so a drag sends at most one value per screen
    // every 200 ms: the latest one, and the last one always. The first change
    // goes at once, so a click reaches the screen without waiting out the
    // 200 ms (powerdevil passes it straight on too).
    property var pendingBrightness: ({})

    // What each screen was last asked for, shown in place of what it reports
    // until a moment after the value has gone out. Until then the screen
    // still reports the level from before the click (and powerdevil may echo
    // it once more), which would pull the knob back before it lands again.
    // A change from elsewhere (the brightness keys) shows once the hold ends.
    // Replaced, never changed in place, so the sliders follow it.
    property var heldBrightness: ({})

    function sendPendingBrightness(): void {
        const pending = pendingBrightness;
        pendingBrightness = {};
        const until = Date.now() + heldRelease.interval;
        const held = Object.assign({}, heldBrightness);
        for (const name in pending) {
            const screen = screens.find(s => s.displayName === name);
            if (screen) {
                screenBrightness.setBrightness(name, Math.max(1, Math.round(pending[name] / 100 * screen.maxBrightness)));
            }
            if (held[name]) {
                held[name] = { percent: held[name].percent, until: until };
            }
        }
        heldBrightness = held;
        heldRelease.restart();
    }

    // Running means a value went out less than 200 ms ago, so the next one
    // waits for the tick. A tick with nothing waiting ends the run, and the
    // change after that goes out at once again.
    Timer {
        id: brightnessWrite
        interval: 200
        onTriggered: {
            if (Object.keys(power.pendingBrightness).length > 0) {
                power.sendPendingBrightness();
                brightnessWrite.start();
            }
        }
    }

    Timer {
        id: heldRelease
        interval: 1000
        onTriggered: {
            const now = Date.now();
            const held = {};
            let waiting = false;
            for (const name in power.heldBrightness) {
                const entry = power.heldBrightness[name];
                if (entry.until === 0 || entry.until > now + 20) {
                    held[name] = entry;
                    waiting = true;
                }
            }
            power.heldBrightness = held;
            if (waiting) {
                heldRelease.restart();
            }
        }
    }

    function queueScreenPercent(displayName: string, value: int): void {
        const percent = Math.max(1, Math.min(100, value));
        pendingBrightness[displayName] = percent;
        const held = Object.assign({}, heldBrightness);
        held[displayName] = { percent: percent, until: 0 };
        heldBrightness = held;
    }

    function writeQueuedBrightness(): void {
        if (!brightnessWrite.running) {
            sendPendingBrightness();
            brightnessWrite.start();
        }
    }

    function setScreenPercent(displayName: string, value: int): void {
        queueScreenPercent(displayName, value);
        writeQueuedBrightness();
    }

    // The level a screen is heading to: the one last asked for while it is
    // still on its way, or the one it reports.
    function currentPercent(screen: QtObject): int {
        if (!screen) {
            return 0;
        }
        const held = heldBrightness[screen.displayName];
        return held !== undefined ? held.percent : screen.percent;
    }

    function stepScreen(displayName: string, step: real): void {
        const screen = screens.find(s => s.displayName === displayName);
        if (screen) {
            setScreenPercent(displayName, Math.round(currentPercent(screen) + step));
        }
    }

    function setAllPercent(value: int): void {
        // Queued together so linked screens change together, not the first
        // at once and the rest a tick later.
        for (const screen of screens) {
            queueScreenPercent(screen.displayName, value);
        }
        writeQueuedBrightness();
    }

    function setBrightnessPercent(value: int): void {
        if (primaryDisplay) {
            setScreenPercent(primaryDisplay.displayName, value);
        }
    }

    function toggleNightLightInhibition(): void {
        nightLight.toggleInhibition();
    }
}
