import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI
import org.kde.plasma.private.brightnesscontrolplugin

// Night light, after Windows 11: the switch, how warm, and when. The
// settings are KWin's own (kwinrc, NightColor), which it rereads when asked.
PageScroll {
    id: page

    // kwinrc's NightColor group, read again after every change made here
    // and whenever KWin reports one (the Quick settings tile, for one). It
    // is one object that is replaced. Bindings that read a counter only to
    // depend on it lost that dependency when the page was compiled ahead
    // of time, so the switches never showed a change until the page was
    // opened again.
    property var settings: read()

    function read() {
        const c = (key, fallback) => System.config("kwinrc", "NightColor", key, fallback);
        return {
            active: c("Active", false),
            mode: c("Mode", ""),
            temperature: c("NightTemperature", 4500),
            dayTemperature: c("DayTemperature", 6500),
            evening: c("EveningBeginFixed", "1800"),
            morning: c("MorningBeginFixed", "0600"),
            latitudeAuto: c("LatitudeAuto", ""),
            longitudeAuto: c("LongitudeAuto", ""),
            latitudeFixed: c("LatitudeFixed", ""),
            longitudeFixed: c("LongitudeFixed", "")
        };
    }

    function refresh() {
        settings = read();
    }

    NightLightControl {
        onEnabledChanged: page.refresh()
        onModeChanged: page.refresh()
        onTargetTemperatureChanged: page.refresh()
    }

    readonly property bool active: settings.active
    // KWin spells the schedule by name; older Loomra OS wrote its number.
    readonly property var modeNames: ["Automatic", "Location", "Times", "Constant"]
    readonly property int mode: {
        const stored = String(settings.mode);
        const named = modeNames.indexOf(stored);
        return named >= 0 ? named : (parseInt(stored) || 0);
    }
    readonly property int temperature: settings.temperature
    // KWin's day colour, used outside the night light hours on a schedule.
    // Daylight (6500K) is no shift at all, which is how it starts.
    readonly property int dayTemperature: settings.dayTemperature
    readonly property bool warmerByDay: dayTemperature < neutral
    readonly property string evening: settings.evening
    readonly property string morning: settings.morning

    // Warmest is 1900K; the strength slider runs from daylight to that.
    readonly property int warmest: 1900
    readonly property int neutral: 6500

    function strengthOf(kelvin) {
        return Math.round((neutral - kelvin) / (neutral - warmest) * 100);
    }

    function kelvinOf(percent) {
        return Math.round(neutral - percent / 100 * (neutral - warmest));
    }

    function set(key, value) {
        System.setConfig("kwinrc", "NightColor", key, value);
        System.reloadKWin();
        refresh();
    }

    // Sunset needs to know where the computer is. With location services
    // on KWin follows them (Automatic); otherwise it uses a place set here,
    // which starts as the time zone's city.
    readonly property bool locating: System.locationServices && AppAccess.locationOn
    readonly property var zone: NightSchedule.zonePlace()
    readonly property real latitude: parseFloat(mode === 0 ? settings.latitudeAuto : settings.latitudeFixed)
    readonly property real longitude: parseFloat(mode === 0 ? settings.longitudeAuto : settings.longitudeFixed)
    readonly property string sunText: {
        // KWin leaves 0, 0 until location services have found the computer.
        if (isNaN(latitude) || isNaN(longitude) || (mode === 0 && latitude === 0 && longitude === 0)) {
            return "";
        }
        const times = NightSchedule.today(latitude, longitude);
        if (!times.on || !times.off) {
            return qsTr("The sun does not set or rise there today");
        }
        return qsTr("Warmer from about %1, back to normal from about %2").arg(Format.time(times.on)).arg(Format.time(times.off));
    }

    function setMany(values) {
        for (const key in values) {
            System.setConfig("kwinrc", "NightColor", key, values[key]);
        }
        System.reloadKWin();
        refresh();
    }

    function useSunset() {
        if (locating) {
            set("Mode", "Automatic");
            return;
        }
        const values = { Mode: "Location" };
        if (settings.latitudeFixed === "" && zone.place !== undefined) {
            values.LatitudeFixed = round(zone.latitude);
            values.LongitudeFixed = round(zone.longitude);
        }
        setMany(values);
    }

    function useZonePlace() {
        setMany({ LatitudeFixed: round(zone.latitude), LongitudeFixed: round(zone.longitude) });
    }

    function round(value) {
        return Math.round(value * 10000) / 10000;
    }

    function coordinateText(value) {
        return isNaN(value) ? "" : Number(round(value)).toLocaleString(Qt.locale(), "f", 4);
    }

    // A point or a comma for the decimals, whichever the person types.
    function parseCoordinate(text, limit) {
        const value = Number(text.trim().replace(",", "."));
        return text.trim().length > 0 && Math.abs(value) <= limit ? value : NaN;
    }

    function setCoordinate(key, text, limit) {
        const value = parseCoordinate(text, limit);
        if (!isNaN(value)) {
            set(key, round(value));
        }
    }

    function hours() {
        const list = [];
        for (let h = 0; h < 24; ++h) {
            for (const m of [0, 30]) {
                const value = (h < 10 ? "0" : "") + h + (m === 0 ? "00" : "30");
                list.push({ value: value, text: Format.time(new Date(2000, 0, 1, h, m)) });
            }
        }
        return list;
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "moon"
                title: qsTr("Night light")
                description: qsTr("Shows warmer colours to help you sleep")
                status: (page.active) ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: page.active
                    Accessible.name: qsTr("Night light")
                    onToggled: page.set("Active", checked)
                }
            }

            UI.SettingRow {
                id: strengthRow
                title: qsTr("Strength")
                enabled: page.active
                // The slider's own value, which starts at the saved strength:
                // reading the setting back after a drag could show the one
                // before it.
                status: qsTr("%1%").arg(Math.round(strength.value))

                UI.Slider {
                    id: strength
                    anchors.verticalCenter: parent.verticalCenter
                    width: 240
                    accessibleName: qsTr("Strength")
                    enabled: page.active
                    from: 0
                    to: 100
                    value: page.strengthOf(page.temperature)
                    onMoved: page.set("NightTemperature", page.kelvinOf(value))
                }
            }

            UI.SettingRow {
                title: qsTr("Schedule night light")
                description: page.mode === 3 ? qsTr("Warmer colours all the time")
                    : page.mode === 2 ? qsTr("Between the hours you choose")
                    : qsTr("From sunset to sunrise where you are")
                enabled: page.active

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Schedule night light")
                    enabled: page.active
                    model: [{ value: 0, text: qsTr("Sunset to sunrise") }, { value: 2, text: qsTr("Set hours") },
                        { value: 3, text: qsTr("All the time") }]
                    readonly property var choice: page.mode === 1 ? 0 : page.mode
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => {
                        if (model[index].value === 0) {
                            page.useSunset();
                        } else {
                            page.set("Mode", page.modeNames[model[index].value]);
                        }
                    }
                }
            }

            UI.SettingRow {
                visible: page.mode === 2
                title: qsTr("Turn on")
                enabled: page.active

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Turn on")
                    enabled: page.active
                    model: page.hours()
                    readonly property var choice: page.evening
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => page.set("EveningBeginFixed", model[index].value)
                }
            }

            UI.SettingRow {
                visible: page.mode === 2
                title: qsTr("Turn off")
                enabled: page.active

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Turn off")
                    enabled: page.active
                    model: page.hours()
                    readonly property var choice: page.morning
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => page.set("MorningBeginFixed", model[index].value)
                }
            }

            // Without location services KWin works sunset out from a place
            // typed here (Mode Location, LatitudeFixed and LongitudeFixed),
            // which never leaves the computer.
            UI.SettingRow {
                visible: page.mode === 1
                title: qsTr("Your location")
                description: qsTr("Night light works out sunset from the place you set here. It stays on this computer.")
                enabled: page.active

                UI.Button {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: page.zone.place !== undefined
                    enabled: page.active
                    text: qsTr("Use %1").arg(page.zone.place || "")
                    onClicked: page.useZonePlace()
                }
            }

            UI.SettingRow {
                visible: page.mode === 1
                title: qsTr("Latitude")
                description: qsTr("Degrees north, with a minus sign for south")
                enabled: page.active

                UI.TextField {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 160
                    accessibleName: qsTr("Latitude")
                    enabled: page.active
                    text: page.coordinateText(page.latitude)
                    placeholderText: page.coordinateText(51.5072)
                    error: text.length > 0 && isNaN(page.parseCoordinate(text, 90))
                    onEditingFinished: page.setCoordinate("LatitudeFixed", text, 90)
                }
            }

            UI.SettingRow {
                visible: page.mode === 1
                title: qsTr("Longitude")
                description: qsTr("Degrees east, with a minus sign for west")
                enabled: page.active

                UI.TextField {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 160
                    accessibleName: qsTr("Longitude")
                    enabled: page.active
                    text: page.coordinateText(page.longitude)
                    placeholderText: page.coordinateText(-0.1276)
                    error: text.length > 0 && isNaN(page.parseCoordinate(text, 180))
                    onEditingFinished: page.setCoordinate("LongitudeFixed", text, 180)
                }
            }

            // Today's times, so it is plain the place is right.
            UI.SettingRow {
                visible: (page.mode === 0 || page.mode === 1) && page.sunText.length > 0
                title: qsTr("Today")
                description: page.sunText
                enabled: page.active
            }

            // KWin only uses the day colour on a schedule; all the time
            // means the night colour all the time.
            UI.SettingRow {
                visible: page.mode !== 3
                title: qsTr("Warmer during the day too")
                description: qsTr("A gentler colour by day, changing over when night light turns on and off")
                status: page.warmerByDay ? qsTr("On") : qsTr("Off")
                enabled: page.active

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: page.warmerByDay
                    Accessible.name: qsTr("Warmer during the day too")
                    enabled: page.active
                    // Starts at half the night strength, so the day is gentler.
                    onToggled: page.set("DayTemperature", checked
                        ? page.kelvinOf(Math.max(10, Math.round(page.strengthOf(page.temperature) / 2))) : page.neutral)
                }
            }

            UI.SettingRow {
                visible: page.mode !== 3 && page.warmerByDay
                title: qsTr("Strength during the day")
                enabled: page.active
                status: qsTr("%1%").arg(Math.round(dayStrength.value))

                // From 1, not 0: none at all is the switch above.
                UI.Slider {
                    id: dayStrength
                    anchors.verticalCenter: parent.verticalCenter
                    width: 240
                    accessibleName: qsTr("Strength during the day")
                    enabled: page.active
                    from: 1
                    to: 100
                    value: page.strengthOf(page.dayTemperature)
                    onMoved: page.set("DayTemperature", page.kelvinOf(value))
                }
            }
        }
    }
}
