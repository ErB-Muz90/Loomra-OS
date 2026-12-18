pragma Singleton

import QtQuick
import WildOS.Settings

// What's new: the builds this computer has had, from the same notes the
// Updates page shows, and whether the newest one with something to say has
// been looked at yet. That drives the dot on Updates in the sidebar and the
// line on Home after an update, until What's new is opened. The build last
// seen is kept in wildosrc [Updates] WhatsNewSeen.
QtObject {
    id: whatsNew

    // Newest first, as Updates.notes gives them, only builds installed here.
    readonly property var builds: Updates.notes.filter(b => b.build <= Updates.installedBuild).slice(0, 10)
    // The newest installed build that changed something a person notices.
    readonly property int latest: {
        const said = builds.find(b => b.items.length > 0);
        return said ? said.build : 0;
    }
    property int seen: Number(System.config("wildosrc", "Updates", "WhatsNewSeen", 0)) || 0
    readonly property bool unseen: latest > 0 && latest > seen

    function markSeen() {
        if (latest > seen) {
            seen = latest;
            System.setConfig("wildosrc", "Updates", "WhatsNewSeen", latest);
        }
    }
}
