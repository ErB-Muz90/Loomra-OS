// A window that snaps glides from where it was to its new place, as on
// Windows: the snap layouts (org.wildos.snap), Windows key + arrows, a
// window dropped on a screen edge and a window sent to another screen.
// KWin moves a window there in one step.
//
// Any change of place or size that the person is not making by dragging
// counts, except maximising and full screen (KWin's maximise effect draws
// those) and small changes, which are an app adjusting its own window.

"use strict";

// Read again when KDE's animation speed changes; 0 with reduced motion.
let duration = 0;

function loadConfig() {
    duration = animationTime(250);
}
// Smaller than this in every direction is an app adjusting itself.
const least = 48;
// A maximise or full screen change and the geometry change it brings arrive
// together; changes this soon after one are left to the maximise effect.
const settle = 400;

function glides(w) {
    return w.normalWindow && w.visible && !w.minimized && !w.fullScreen && !w.move && !w.resize;
}

function manage(w) {
    w.windowMaximizedStateAboutToChange.connect(win => { win.wildosGlideQuiet = Date.now(); });
    w.windowMaximizedStateChanged.connect(win => { win.wildosGlideQuiet = Date.now(); });
    w.windowFullScreenChanged.connect(win => { win.wildosGlideQuiet = Date.now(); });
    w.windowFrameGeometryChanged.connect(onGeometry);
}

function onGeometry(w, old) {
    if (!glides(w) || (w.wildosGlideQuiet && Date.now() - w.wildosGlideQuiet < settle)) {
        return;
    }
    const now = w.geometry;
    const moved = Math.abs(now.x - old.x) >= least || Math.abs(now.y - old.y) >= least;
    const resized = Math.abs(now.width - old.width) >= least || Math.abs(now.height - old.height) >= least;
    if (!moved && !resized) {
        return;
    }
    // A second snap during a glide starts again from KWin's last place.
    const from = old;
    if (w.wildosGlide !== undefined) {
        cancel(w.wildosGlide);
        delete w.wildosGlide;
    }
    // Scripted effects take only Qt's named curves; OutQuint is the nearest to
    // Loomra OS's one ease out, cubic-bezier(.22, 1, .3, 1).
    w.wildosGlide = animate({
        window: w,
        duration: duration,
        animations: [{
            type: Effect.Size,
            from: { value1: from.width, value2: from.height },
            to: { value1: now.width, value2: now.height },
            curve: QEasingCurve.OutQuint
        }, {
            type: Effect.Translation,
            from: {
                value1: from.x - now.x - (now.width / 2 - from.width / 2),
                value2: from.y - now.y - (now.height / 2 - from.height / 2)
            },
            to: { value1: 0, value2: 0 },
            curve: QEasingCurve.OutQuint
        }]
    });
}

effect.animationEnded.connect(w => { delete w.wildosGlide; });
// A window that has just opened is often still being placed and sized by
// its app; that is not a snap.
effects.windowAdded.connect(w => {
    manage(w);
    w.wildosGlideQuiet = Date.now() + 400;
});
for (const w of effects.stackingOrder) {
    manage(w);
}

effect.configChanged.connect(loadConfig);
loadConfig();
