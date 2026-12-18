// Dates and times in the regional format chosen in Settings > Language and
// region (LC_TIME, from UI.RegionFormat, which follows a change at once where
// Qt.locale() waits for the next sign-in), with day and month names in
// the display language chosen in Settings (LANGUAGE), as Mail's Formats.js
// does, so a French taskbar says "lundi" whatever the regional format.
// Times also follow the 12 or 24-hour clock chosen in Settings > Date and
// time. Both come through UI, the WildOS.UI import of the file that imports
// this one (a .import here would hide QtQuick's Locale from it).

function names() {
    const languages = Qt.locale().uiLanguages;
    const first = languages.length > 0 ? languages[0] : "";
    return first === "" || first === "C" || first.startsWith("en") ? Qt.locale("en_GB") : Qt.locale(first.replace("-", "_"));
}

// The formats are TimeFormat's properties, so a binding that calls this
// follows a change of clock in Settings straight away.
function time(when, seconds) {
    return Qt.locale(UI.RegionFormat.time).toString(when, seconds ? UI.TimeFormat.secondsFormat : UI.TimeFormat.shortFormat);
}

function shortDate(when) {
    return names().toString(when, Qt.locale(UI.RegionFormat.time).dateFormat(Locale.ShortFormat));
}

// Qt writes UK dates as "Monday, 9 November"; the design has no comma.
function longFormat() {
    return Qt.locale(UI.RegionFormat.time).dateFormat(Locale.LongFormat).replace(/^dddd, d MMMM/, "dddd d MMMM");
}

function longDate(when) {
    return names().toString(when, longFormat());
}

// The long date without its year: "Monday 9 November", "Monday, November 9".
function dayAndMonth(when) {
    return names().toString(when, longFormat().replace(/[,.\s]*y+[.年]?/, "").trim());
}

// The day and month alone, both as two digits, in the order and with the
// separator of the regional short date: "09/11" in the UK, "11/09" in the
// US, "09.11" in Germany. For the clock on a rail, where a year will not
// fit. Formats without a day and month fall back to the UK's.
function dayMonthFormat() {
    const parts = Qt.locale(UI.RegionFormat.time).dateFormat(Locale.ShortFormat).match(/d+|M+|y+|[^dMy]+/g) || [];
    const day = parts.findIndex(part => part === "d" || part === "dd");
    const month = parts.findIndex(part => part === "M" || part === "MM");
    if (day < 0 || month < 0) {
        return "dd/MM";
    }
    const between = parts.slice(Math.min(day, month) + 1, Math.max(day, month)).filter(part => !/^[dMy]/.test(part));
    const separator = between.length > 0 ? between[0].trim() || between[0] : "/";
    return day < month ? "dd" + separator + "MM" : "MM" + separator + "dd";
}

function dayMonth(when) {
    return names().toString(when, dayMonthFormat());
}

// 0 for Sunday to 6 for Saturday, as Date.getDay() numbers them.
function firstDayOfWeek() {
    return Qt.locale(UI.RegionFormat.time).firstDayOfWeek;
}
