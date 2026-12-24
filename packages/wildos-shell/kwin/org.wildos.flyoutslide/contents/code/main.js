// The clock's flyout is two windows: Plasma's popup with the calendar, and
// the notifications card above it (org.wildos.clock's ClockFlyout). As on
// Windows 11, the pair slides in from the screen's side edge as one panel
// and slides back out to it when closed. KWin's sliding pop-ups effect would
// move each from its own place, so they arrived as two pieces.
//
// The clock names the two windows (their titles); the grab keeps the other
// pop-up effects off them. Both travel from the same edge at the same pace:
// the right one, or the left when the flyout sits on the left half of the
// screen (a taskbar on the left, Settings > Personalisation > Taskbar).
//
// The two windows reach the compositor a frame or two apart, and the card
// lays itself out only once it is on screen, so after the list changed it
// arrives at its old height and then shrinks and moves into place. Started
// as they arrived, the panel tore in two and then jumped. So each waits out
// of sight until both are there and neither has moved for a moment, never
// longer than waitTime in all, and then both start on the same frame.

"use strict";

const titles = ["Loomra OS clock calendar", "Loomra OS clock notifications"];
// A side slide covers far more ground than the pop-ups that rise from the
// taskbar, so it takes longer to look like the same speed. Read again when
// KDE's animation speed changes; 0 with reduced motion.
let openTime = 0;
let closeTime = 0;

function loadConfig() {
    openTime = animationTime(320);
    closeTime = animationTime(180);
}
const quietTime = 34;
const waitTime = 300;
// Past the edge by this much more, so the glass's blur and shadow, which
// reach outside the window, stay off the screen too.
const clearance = 64;

let pending = [];
let firstAt = 0;

function ours(w) {
    return titles.indexOf(w.caption) >= 0;
}

function screenOf(w) {
    return w.screen ? w.screen.geometry : effects.virtualScreenGeometry;
}

// How far along x the window has to move to be just past the screen edge it
// comes from. Both windows of the flyout share their left edge closely
// enough that they cover it at the same speed.
function offscreen(w) {
    const s = screenOf(w);
    if (w.x + w.width / 2 < s.x + s.width / 2) {
        return s.x - (w.x + w.width) - clearance;
    }
    return s.x + s.width - w.x + clearance;
}

// Scripted effects take only Qt's named curves; OutQuint is the nearest to
// Loomra OS's one ease out, cubic-bezier(.22, 1, .3, 1). The fade only covers
// the start, where a window off the screen's edge could show on the next
// screen along.
function slideIn(w) {
    w.wildosFlyoutSlide = animate({
        window: w,
        duration: openTime,
        animations: [
            { type: Effect.Translation, from: { value1: offscreen(w), value2: 0 }, to: { value1: 0, value2: 0 }, curve: QEasingCurve.OutQuint },
            { type: Effect.Opacity, from: 0.0, to: 1.0, curve: QEasingCurve.OutExpo }
        ]
    });
}

function unhold(w) {
    if (w.wildosFlyoutHold !== undefined) {
        cancel(w.wildosFlyoutHold);
        delete w.wildosFlyoutHold;
    }
}

// Out of sight past the screen edge; the hold ending is the effect's clock.
function hold(w) {
    unhold(w);
    w.wildosFlyoutHold = animate({
        window: w,
        duration: quietTime,
        animations: [
            { type: Effect.Translation, from: { value1: offscreen(w), value2: 0 }, to: { value1: offscreen(w), value2: 0 } },
            { type: Effect.Opacity, from: 0.0, to: 0.0 }
        ]
    });
}

function release() {
    const windows = pending;
    pending = [];
    for (const w of windows) {
        unhold(w);
    }
    for (const w of windows) {
        if (!w.deleted) {
            slideIn(w);
        }
    }
}

effects.windowAdded.connect(w => {
    if (!ours(w)) {
        return;
    }
    effect.grab(w, Effect.WindowAddedGrabRole, true);
    if (pending.length === 0) {
        firstAt = Date.now();
    }
    pending.push(w);
    if (!w.wildosFlyoutWatched) {
        w.wildosFlyoutWatched = true;
        // Moving restarts the wait, but never past waitTime: on a slow
        // machine the card kept settling for most of a second and the panel
        // sat off screen all that time.
        w.windowFrameGeometryChanged.connect(() => {
            if (pending.indexOf(w) < 0) {
                return;
            }
            if (Date.now() - firstAt >= waitTime) {
                release();
                return;
            }
            for (const p of pending) {
                hold(p);
            }
        });
    }
    for (const p of pending) {
        hold(p);
    }
});

// KWin 6.3 hands scripts 0 for the animation's id, so the hold can't be
// told apart by id. While a window waits in pending, the hold is the only
// animation it has; its two parts end together, and the first one through
// clears the hold so the second is ignored.
effect.animationEnded.connect(w => {
    if (w.wildosFlyoutHold === undefined || pending.indexOf(w) < 0) {
        return;
    }
    delete w.wildosFlyoutHold;
    if (pending.length >= titles.length || Date.now() - firstAt >= waitTime) {
        release();
    } else {
        hold(w);
    }
});

effects.windowClosed.connect(w => {
    if (!ours(w)) {
        return;
    }
    const at = pending.indexOf(w);
    if (at >= 0) {
        pending.splice(at, 1);
    }
    effect.grab(w, Effect.WindowClosedGrabRole, true);
    unhold(w);
    if (w.wildosFlyoutSlide !== undefined) {
        cancel(w.wildosFlyoutSlide);
    }
    animate({
        window: w,
        duration: closeTime,
        animations: [
            { type: Effect.Translation, from: { value1: 0, value2: 0 }, to: { value1: offscreen(w), value2: 0 }, curve: QEasingCurve.InCubic },
            { type: Effect.Opacity, from: 1.0, to: 0.0, curve: QEasingCurve.InQuint }
        ]
    });
});

effect.configChanged.connect(loadConfig);
loadConfig();
