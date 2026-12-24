// Minimise, restore from the taskbar, maximise and restore down as Windows
// 11 draws them, in place of KWin's squash and maximise effects.
//
// Minimising, the window keeps its shape: it shrinks to under a third of
// its size towards its taskbar button and fades out on the way, rather
// than being squeezed to the button's shape as squash does. Restoring runs
// the same path back, a little slower, slowing as it lands. Maximising and
// restoring down glide the frame to its new place while the old picture
// fades into the new. A window with no taskbar button goes towards the
// middle of the bottom of its screen.
//
// Scripted effects take only Qt's named curves; OutQuint is the nearest to
// Loomra OS's one ease out, cubic-bezier(.22, 1, .3, 1), as in snapglide.
// With animations off (reduced motion) KWin's animationTime gives 0 and
// nothing is drawn.

"use strict";

// The size a minimised window shrinks to, as a share of its own.
const smallest = 0.3;

let minimiseTime = 0;
let restoreTime = 0;
let maximiseTime = 0;

function loadConfig() {
    minimiseTime = animationTime(200);
    restoreTime = animationTime(250);
    maximiseTime = animationTime(200);
}

// Where a window goes when minimised: the middle of its taskbar button, or
// of the bottom of its screen when it has none.
function target(w) {
    const icon = w.iconGeometry;
    if (icon.width > 0 && icon.height > 0) {
        return { x: icon.x + icon.width / 2, y: icon.y + icon.height / 2 };
    }
    const s = w.screen ? w.screen.geometry : effects.virtualScreenGeometry;
    return { x: s.x + s.width / 2, y: s.y + s.height };
}

function shrunk(w) {
    const g = w.geometry;
    const to = target(w);
    return {
        size: { value1: g.width * smallest, value2: g.height * smallest },
        offset: { value1: to.x - (g.x + g.width / 2), value2: to.y - (g.y + g.height / 2) }
    };
}

function full(w) {
    const g = w.geometry;
    return {
        size: { value1: g.width, value2: g.height },
        offset: { value1: 0, value2: 0 }
    };
}

function stop(w, name) {
    if (w[name] !== undefined) {
        cancel(w[name]);
        delete w[name];
    }
}

// KWin 6.3 hands scripts 0 for an ended animation's id, so each animation
// keeps when it is due to finish and animationEnded clears the ones whose
// time is up.
function due(w, name, duration) {
    w[name + "Start"] = Date.now();
    w[name + "End"] = Date.now() + duration;
}

// Played backwards from where it had got, it takes as long again as it had
// run.
function reversed(w, name) {
    const now = Date.now();
    const ran = Math.max(0, now - (w[name + "Start"] || now));
    w[name + "Start"] = now - Math.max(0, (w[name + "End"] || now) - now);
    w[name + "End"] = now + ran;
}

function minimised(w) {
    if (minimiseTime <= 0 || effects.hasActiveFullScreenEffect) {
        return;
    }
    if (w.wildosRestore !== undefined && redirect(w.wildosRestore, Effect.Backward)) {
        reversed(w, "wildosRestore");
        return;
    }
    stop(w, "wildosRestore");
    stop(w, "wildosMinimise");
    const from = full(w);
    const to = shrunk(w);
    w.wildosMinimise = animate({
        window: w,
        duration: minimiseTime,
        animations: [
            { type: Effect.Size, from: from.size, to: to.size, curve: QEasingCurve.OutQuint },
            { type: Effect.Translation, from: from.offset, to: to.offset, curve: QEasingCurve.OutQuint },
            { type: Effect.Opacity, from: 1.0, to: 0.0, curve: QEasingCurve.OutQuad }
        ]
    });
    due(w, "wildosMinimise", minimiseTime);
}

function restored(w) {
    if (restoreTime <= 0 || effects.hasActiveFullScreenEffect) {
        return;
    }
    if (w.wildosMinimise !== undefined && redirect(w.wildosMinimise, Effect.Backward)) {
        reversed(w, "wildosMinimise");
        return;
    }
    stop(w, "wildosMinimise");
    stop(w, "wildosRestore");
    const from = shrunk(w);
    const to = full(w);
    w.wildosRestore = animate({
        window: w,
        duration: restoreTime,
        animations: [
            { type: Effect.Size, from: from.size, to: to.size, curve: QEasingCurve.OutQuint },
            { type: Effect.Translation, from: from.offset, to: to.offset, curve: QEasingCurve.OutQuint },
            { type: Effect.Opacity, from: 0.0, to: 1.0, curve: QEasingCurve.OutQuad }
        ]
    });
    due(w, "wildosRestore", restoreTime);
}

function maximiseAboutToChange(w) {
    if (maximiseTime <= 0 || !w.visible) {
        return;
    }
    w.wildosOldGeometry = Object.assign({}, w.geometry);
    stop(w, "wildosMaximise");
    if (w.wildosFade === undefined || !retarget(w.wildosFade, 1.0, maximiseTime)) {
        w.wildosFade = animate({
            window: w,
            duration: maximiseTime,
            animations: [{ type: Effect.CrossFadePrevious, from: 0.0, to: 1.0, curve: QEasingCurve.OutQuint }]
        });
    }
    due(w, "wildosFade", maximiseTime);
}

function maximiseChanged(w) {
    if (maximiseTime <= 0 || !w.visible || !w.wildosOldGeometry) {
        return;
    }
    const old = w.wildosOldGeometry;
    const now = w.geometry;
    // Blur behind a translucent window follows it while it moves.
    w.setData(Effect.WindowForceBlurRole, true);
    w.wildosMaximise = animate({
        window: w,
        duration: maximiseTime,
        animations: [{
            type: Effect.Size,
            from: { value1: old.width, value2: old.height },
            to: { value1: now.width, value2: now.height },
            curve: QEasingCurve.OutQuint
        }, {
            type: Effect.Translation,
            from: {
                value1: old.x - now.x - (now.width / 2 - old.width / 2),
                value2: old.y - now.y - (now.height / 2 - old.height / 2)
            },
            to: { value1: 0, value2: 0 },
            curve: QEasingCurve.OutQuint
        }]
    });
    due(w, "wildosMaximise", maximiseTime);
}

// An app that resizes itself again while the glide runs would be drawn at
// the wrong size, so the glide stops there.
function geometryChanged(w, old) {
    if (w.wildosMaximise === undefined || !w.wildosOldGeometry) {
        return;
    }
    const now = w.geometry;
    if (now.width === old.width && now.height === old.height) {
        return;
    }
    if (w.wildosOldGeometry.width === old.width && w.wildosOldGeometry.height === old.height) {
        return;
    }
    stop(w, "wildosMaximise");
    stop(w, "wildosFade");
    w.setData(Effect.WindowForceBlurRole, null);
}

function manage(w) {
    w.minimizedChanged.connect(() => {
        if (w.minimized) {
            minimised(w);
        } else {
            restored(w);
        }
    });
    w.windowMaximizedStateAboutToChange.connect(maximiseAboutToChange);
    w.windowMaximizedStateChanged.connect(maximiseChanged);
    w.windowFrameGeometryChanged.connect(geometryChanged);
}

effect.animationEnded.connect(w => {
    // A little slack: the end can come a frame before the time is up.
    const now = Date.now() + 20;
    if (w.wildosMaximise !== undefined && now >= w.wildosMaximiseEnd) {
        delete w.wildosMaximise;
        w.setData(Effect.WindowForceBlurRole, null);
    }
    for (const name of ["wildosFade", "wildosMinimise", "wildosRestore"]) {
        if (w[name] !== undefined && now >= w[name + "End"]) {
            delete w[name];
        }
    }
});
effect.configChanged.connect(loadConfig);
effects.windowAdded.connect(manage);
for (const w of effects.stackingOrder) {
    manage(w);
}
loadConfig();
