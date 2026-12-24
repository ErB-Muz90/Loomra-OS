// Windows key shortcuts as Windows 11 has them, where KWin has no action
// or does something else with the keys:
//
//   Win+Up         maximise; a window snapped to a half goes to the top
//                  quarter, one in a bottom quarter back to the half
//   Win+Down       restore a maximised window; a snapped half goes to the
//                  bottom quarter, a top quarter back to the half; anything
//                  else is minimised
//   Win+Home       minimise every window but the one in use, and again to
//                  bring them back
//   Win+M          minimise every window; Win+Shift+M brings them back
//   Win+Shift+Up   stretch the window to the screen's full height
//   Win+Shift+Down undo that, or minimise
//   Win+Ctrl+D     add a desktop and go to it
//   Win+Ctrl+F4    close the desktop in use; its windows move to the next
//   Win+X          the Start button's menu
//   Win+A          quick settings
//   Win+N          notifications and the calendar (Win+Alt+D too)
//
// KWin's quick tile top and bottom give up Win+Up and Win+Down (branding's
// kglobalshortcutsrc, and window-keys for accounts made before this).

"use strict";

// A snapped window may sit a few pixels off its share of the screen
// (rounding, an app that sizes in steps of a character).
const slack = 12;

function inUse() {
    const w = workspace.activeWindow;
    return w && w.normalWindow && !w.desktopWindow && !w.dock ? w : null;
}

// Which half or quarter of its screen a window fills: { side: "Left" or
// "Right", row: "" for the full height, "Top" or "Bottom" }, or null when
// it is not snapped to one.
function snapped(w) {
    const area = workspace.clientArea(KWin.MaximizeArea, w);
    const g = w.frameGeometry;
    const near = (a, b) => Math.abs(a - b) <= slack;
    const half = near(g.width, area.width / 2);
    const left = half && near(g.x, area.x);
    const right = half && near(g.x + g.width, area.x + area.width);
    if (!left && !right) {
        return null;
    }
    let row = null;
    if (near(g.y, area.y) && near(g.height, area.height)) {
        row = "";
    } else if (near(g.y, area.y) && near(g.height, area.height / 2)) {
        row = "Top";
    } else if (near(g.y + g.height, area.y + area.height) && near(g.height, area.height / 2)) {
        row = "Bottom";
    }
    return row === null ? null : { side: left ? "Left" : "Right", row: row };
}

function up() {
    const w = inUse();
    if (!w || w.maximizeMode === 3 || w.fullScreen) {
        return;
    }
    const at = snapped(w);
    if (at && at.row === "") {
        workspace["slotWindowQuickTileTop" + at.side]();
    } else if (at && at.row === "Bottom") {
        workspace["slotWindowQuickTile" + at.side]();
    } else if (w.maximizable) {
        w.setMaximize(true, true);
    }
}

function down() {
    const w = inUse();
    if (!w || w.fullScreen) {
        return;
    }
    if (w.maximizeMode !== 0) {
        w.setMaximize(false, false);
        return;
    }
    const at = snapped(w);
    if (at && at.row === "") {
        workspace["slotWindowQuickTileBottom" + at.side]();
    } else if (at && at.row === "Top") {
        workspace["slotWindowQuickTile" + at.side]();
    } else if (w.minimizable) {
        w.minimized = true;
    }
}

// maximizeMode: 1 is the full height only, 2 the full width only, 3 both.
function stretch() {
    const w = inUse();
    if (!w || w.fullScreen || !w.maximizable || (w.maximizeMode & 1)) {
        return;
    }
    w.setMaximize(true, (w.maximizeMode & 2) !== 0);
}

function unstretch() {
    const w = inUse();
    if (!w || w.fullScreen) {
        return;
    }
    if (w.maximizeMode & 1) {
        w.setMaximize(false, (w.maximizeMode & 2) !== 0);
    } else if (w.minimizable) {
        w.minimized = true;
    }
}

function addDesktop() {
    const count = workspace.desktops.length;
    workspace.createDesktop(count, "");
    const desktops = workspace.desktops;
    if (desktops.length > count) {
        workspace.currentDesktop = desktops[desktops.length - 1];
    }
}

// As on Windows, the one to its left is shown next, and its windows go there.
function closeDesktop() {
    const desktops = workspace.desktops;
    if (desktops.length < 2) {
        return;
    }
    const closing = workspace.currentDesktop;
    const index = desktops.indexOf(closing);
    const next = desktops[index > 0 ? index - 1 : 1];
    workspace.windowList().forEach(w => {
        if (!w.onAllDesktops && w.desktops.indexOf(closing) !== -1) {
            const kept = w.desktops.filter(d => d !== closing);
            w.desktops = kept.indexOf(next) === -1 ? kept.concat([next]) : kept;
        }
    });
    workspace.currentDesktop = next;
    workspace.removeDesktop(closing);
}

// The windows a "minimise everything" touches: those on the taskbar on
// the desktop being shown, on every screen, as on Windows.
function onTaskbar(w) {
    return w.normalWindow && w.minimizable && !w.skipTaskbar
        && (w.onAllDesktops || w.desktops.indexOf(workspace.currentDesktop) !== -1);
}

// Brought back bottom first, so they stack as they did.
function bringBack(windows) {
    windows.filter(w => w && w.minimized)
        .sort((a, b) => a.stackingOrder - b.stackingOrder)
        .forEach(w => { w.minimized = false; });
}

// Win+Home, which Windows calls Aero Shake.
let shaken = null;

function minimiseOthers() {
    const keep = inUse();
    if (shaken && shaken.keep === keep && shaken.windows.some(w => w && w.minimized)) {
        bringBack(shaken.windows);
        shaken = null;
        if (keep) {
            workspace.activeWindow = keep;
        }
        return;
    }
    if (!keep) {
        return;
    }
    // Its own dialogs stay with it.
    const others = workspace.windowList().filter(w => w !== keep && onTaskbar(w) && !w.minimized && w.transientFor !== keep);
    others.forEach(w => { w.minimized = true; });
    shaken = others.length > 0 ? { keep: keep, windows: others } : null;
}

let allMinimised = [];

function minimiseAll() {
    const windows = workspace.windowList().filter(w => onTaskbar(w) && !w.minimized);
    windows.forEach(w => { w.minimized = true; });
    // A second Win+M finds nothing new, and Win+Shift+M still brings back
    // the first lot.
    if (windows.length > 0) {
        allMinimised = windows;
    }
    shaken = null;
}

function restoreMinimised() {
    bringBack(allMinimised);
    allMinimised = [];
}

// The Start button, quick settings and the clock are in plasmashell; the
// taskbar on the screen in use answers, or the main screen's when that one
// has none (org.wildos.shell's ShellRequests).
function askShell(what) {
    const screen = workspace.activeScreen;
    callDBus("org.kde.plasmashell", "/org/wildos/Shell", "org.wildos.Shell", "Open", what, screen ? screen.name : "");
}

registerShortcut("Loomra OS maximise", "Maximise the window, or snap it up", "Meta+Up", up);
registerShortcut("Loomra OS restore or minimise", "Restore or minimise the window, or snap it down", "Meta+Down", down);
registerShortcut("Loomra OS minimise others", "Minimise every window but the one in use", "Meta+Home", minimiseOthers);
registerShortcut("Loomra OS minimise all", "Minimise every window", "Meta+M", minimiseAll);
registerShortcut("Loomra OS restore minimised", "Bring back the minimised windows", "Meta+Shift+M", restoreMinimised);
registerShortcut("Loomra OS stretch", "Stretch the window to the full height of the screen", "Meta+Shift+Up", stretch);
registerShortcut("Loomra OS unstretch", "Undo stretching the window, or minimise it", "Meta+Shift+Down", unstretch);
registerShortcut("Loomra OS new desktop", "Add a desktop and go to it", "Meta+Ctrl+D", addDesktop);
registerShortcut("Loomra OS close desktop", "Close the desktop in use", "Meta+Ctrl+F4", closeDesktop);
registerShortcut("Loomra OS start menu", "Open the Start button's menu", "Meta+X", () => askShell("startmenu"));
registerShortcut("Loomra OS quick settings", "Open quick settings", "Meta+A", () => askShell("quicksettings"));
registerShortcut("Loomra OS calendar", "Open the calendar and notifications", "Meta+Alt+D", () => askShell("calendar"));
registerShortcut("Loomra OS notifications", "Open notifications and the calendar", "Meta+N", () => askShell("calendar"));
