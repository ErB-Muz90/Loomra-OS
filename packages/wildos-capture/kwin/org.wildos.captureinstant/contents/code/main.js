// Print Screen freezes the screen under Capture's toolbar (wildos-capture's
// Overlay), and as on Windows 11 the frozen screen must simply be there,
// with nothing moving. It is a full-screen layer surface, which KWin counts
// as an ordinary window, so its scale effect zoomed and faded the whole
// screen in on Print Screen and out again after the capture (#283). The
// same goes for the brief dim after Windows key + Print Screen, which runs
// its own fade.
//
// The grabs keep KWin's open and close animations off those windows and
// nothing else: the editor and Capture's other windows animate as usual.

"use strict";

function ours(w) {
    // Layer surfaces carry the program's own name as their class; the
    // editor's windows are switchable, so they never match.
    if (w.popupWindow || w.hasDecoration || !w.skipSwitcher) {
        return false;
    }
    if (w.windowClass.split(" ")[0] !== "wildos-screenshot") {
        return false;
    }
    const s = w.screen ? w.screen.geometry : effects.virtualScreenGeometry;
    return w.width >= s.width && w.height >= s.height;
}

effects.windowAdded.connect(w => {
    if (ours(w)) {
        effect.grab(w, Effect.WindowAddedGrabRole, true);
    }
});

// Grabbed with nothing to play, so it goes at once.
effects.windowClosed.connect(w => {
    if (ours(w)) {
        effect.grab(w, Effect.WindowClosedGrabRole, true);
    }
});
