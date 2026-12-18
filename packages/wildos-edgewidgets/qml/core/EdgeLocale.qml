pragma Singleton

import QtQuick

// Day and month names in the display language chosen in Settings
// (LANGUAGE), with dates still laid out in the regional format
// (LC_TIME), as Mail's and the taskbar clock's Formats.js do. The regional
// format's names alone would be wrong for the display language: a Dutch
// display language with an English region said "Thursday".
QtObject {
    readonly property var names: {
        const languages = Qt.locale().uiLanguages;
        const first = languages.length > 0 ? languages[0] : "";
        return first === "" || first === "C" || first.startsWith("en") ? Qt.locale("en_GB") : Qt.locale(first.replace("-", "_"));
    }

    function dayName(day, format) {
        return names.dayName(day, format);
    }

    // A date in the regional format's layout, with the display language's
    // names.
    function date(when, format) {
        return names.toString(when, format);
    }
}
