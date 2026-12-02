pragma Singleton

import QtQuick

// The pinned apps, shared by the taskbars on each display (one Plasma shell
// runs them all): pinning or unpinning on one changes every one, as on
// Windows. Empty until the first taskbar loads its own list.
QtObject {
    property var launchers: null

    function share(list: var): void {
        if (JSON.stringify(list) !== JSON.stringify(launchers)) {
            launchers = Array.from(list);
        }
    }
}
