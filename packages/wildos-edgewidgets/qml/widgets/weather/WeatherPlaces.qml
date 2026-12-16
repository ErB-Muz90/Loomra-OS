import QtQuick
import org.kde.plasma.plasma5support as P5Support
import org.kde.plasma.private.weather as Weather

// Finds weather places by the name the person types, through Plasma's
// weather engine: the same providers and search as the top bar's Weather
// (org.wildos.topbar WeatherLocator). Unlike the top bar it never starts
// from the time zone's city: the place comes only from what is typed.
// Vietnam's provinces, districts and wards, which the providers don't
// know, come from VietnamPlaces alongside.
Item {
    id: places

    // [{ name, source }] or, for Vietnam, [{ name, title, vn }] from the
    // last search, places named exactly as typed first.
    readonly property var results: vietnamFirst
        ? vietnam.results.concat(providerResults) : providerResults.concat(vietnam.results)
    property var providerResults: []
    property bool providersSearching: false
    // Past the time limit nothing still out (a provider that never answers,
    // or the Vietnamese place list unreachable from here) keeps the search
    // showing as under way.
    property bool timedOut: false
    readonly property bool searching: (providersSearching || vietnam.searching) && !timedOut
    property string searchedFor: ""

    // Vietnamese places lead for someone whose regional format or language
    // is Vietnamese, or who typed Vietnamese letters.
    readonly property bool vietnamFirst: country === "VN" || Qt.locale().name.startsWith("vi")
        || vietnam.looksVietnamese(searchedFor)

    function resolve(place: var, done: var): void {
        vietnam.resolve(place, done);
    }

    // Providers for this PC's part of the world, by the regional format's
    // country, rank first. Nothing is detected: the regional format is a
    // setting the person chose.
    readonly property string country: (Qt.locale().name.split("_")[1] || "").toUpperCase()
    readonly property var nearProviders: ({ GB: ["bbcukmet"], IE: ["bbcukmet"], DE: ["dwd"], AT: ["dwd"], CH: ["dwd"],
                                            CA: ["envcan"], US: ["noaa"] })[country] || []

    function rank(place: var, query: string): real {
        const parts = String(place.source).split("|");
        const words = String(parts[2] || "").split(",").map(w => w.trim());
        let score = words[0].toLowerCase() === query.toLowerCase() ? 2 : 0;
        if (country.length > 0 && words.length > 1 && words[words.length - 1] === country) {
            score += 1.5;
        }
        if (nearProviders.indexOf(parts[0]) >= 0) {
            score += 1;
        }
        return score;
    }

    readonly property var fallbackProviders: ["bbcukmet", "dwd", "envcan", "noaa", "wettercom"]
    readonly property var providers: {
        // { "plasma_engine_bbcukmet": "BBC Weather|bbcukmet", ... }
        const ions = ionsEngine.data["ions"];
        const ids = ions ? Object.keys(ions).map(key => String(ions[key]).split("|")[1]).filter(id => !!id) : [];
        return ids.length > 0 ? ids : fallbackProviders;
    }

    function search(text: string): void {
        const query = text.trim();
        searchedFor = query;
        vietnam.search(query);
        if (query.length === 0) {
            providersSearching = false;
            providerResults = [];
            locations.clear();
            return;
        }
        providersSearching = true;
        locations.searchLocations(query, providers);
        timedOut = false;
        searchLimit.restart();
    }

    // What the providers found for searchString, best match first.
    function takeResults(searchString: string): void {
        const list = [];
        for (let i = 0; i < locations.rowCount(); ++i) {
            const source = locations.valueForListIndex(i);
            if (source) {
                list.push({ name: locations.nameForListIndex(i), source: source });
            }
        }
        const scored = list.map((place, i) => ({ place: place, score: places.rank(place, searchString), i: i }));
        scored.sort((a, b) => b.score - a.score || a.i - b.i);
        places.providerResults = scored.map(s => s.place);
        places.providersSearching = false;
    }

    // The search only reports done once every provider has answered, and
    // one that never does (seen from Brazil, #206) left it searching for
    // ever. After a while it shows what the others found.
    Timer {
        id: searchLimit
        interval: 10000
        onTriggered: {
            places.timedOut = true;
            if (places.providersSearching) {
                places.takeResults(places.searchedFor);
            }
        }
    }

    VietnamPlaces {
        id: vietnam
    }

    P5Support.DataSource {
        id: ionsEngine
        engine: "weather"
        connectedSources: ["ions"]
    }

    Weather.LocationListModel {
        id: locations
        onLocationSearchDone: (success, searchString) => {
            if (searchString !== places.searchedFor) {
                return;
            }
            searchLimit.stop();
            places.takeResults(searchString);
        }
    }
}
