// Takes Loomra OS widgets whose package is no longer installed off every
// taskbar. Going from Beta back to Stable installs Stable's older versions,
// and a widget only Beta had stays on the bar as a "package does not exist"
// error. Prints the ids it took off, one per line, so taskbar-items can
// forget they were added and add them again when they come back.
var known = {};
knownWidgetTypes.forEach(function (id) {
    known[id] = true;
});
var gone = {};
// No list to go by (the taskbar's own widget always has a package): touch
// nothing rather than empty the bar.
(known["org.wildos.tasks"] ? panels() : []).forEach(function (p) {
    p.widgets().forEach(function (w) {
        var id = w.type;
        if (id.indexOf("org.wildos.") !== 0 || known[id]) {
            return;
        }
        // The layout locks the bar and its widgets (see taskbar-arrange.js).
        var locked = p.locked;
        p.locked = false;
        w.locked = false;
        w.remove();
        p.locked = locked;
        gone[id] = true;
    });
});
Object.keys(gone).forEach(function (id) {
    print(id + "\n");
});
