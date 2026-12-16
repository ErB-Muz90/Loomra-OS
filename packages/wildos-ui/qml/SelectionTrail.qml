pragma Singleton

import QtQuick

// Where SelectionPill keeps the pill a selection has just left, so the pill
// of the row it moves to can start out from there. Only the last second is
// kept; a pill arriving later than that simply appears.
QtObject {
    property var departures: []

    function leave(item, window, group, sceneY, length) {
        const now = Date.now();
        departures = departures.filter(d => now - d.time < 1000 && d.item !== item);
        departures.push({ item: item, window: window, group: group, sceneY: sceneY, length: length, time: now });
    }

    // The pill that left the same list in this window a moment ago, taken
    // so no other pill starts from it too.
    function claim(window, group) {
        const now = Date.now();
        let found = null;
        departures = departures.filter(d => {
            if (now - d.time >= 1000) {
                return false;
            }
            if (!found && d.window === window && d.group === group && now - d.time < 200) {
                found = d;
                return false;
            }
            return true;
        });
        return found;
    }
}
