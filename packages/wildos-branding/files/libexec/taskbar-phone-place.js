// Puts the phone icon just before Wi-Fi, sound and battery (quick settings),
// where it sits beside the other connections. A taskbar made before this had
// it beside the security chip. Shared by taskbar-phone.js (a taskbar that
// has no phone icon yet) and taskbar-phone-moved.js (one that has it in the
// old place); taskbar-items runs each once per account, on a running shell.
function placePhone(p) {
    var settings = p.widgets("org.wildos.quicksettings");
    if (settings.length === 0) {
        return;
    }
    // The layout locks the bar, and Plasma adds nothing to a locked one.
    var locked = p.locked;
    p.locked = false;
    p.widgets("org.wildos.phone").forEach(function (w) {
        w.remove();
    });
    // The input indicator belongs between the phone and quick settings, as
    // on Windows 11, so a bar that has one gets it again after the phone.
    // Hidden items have no place on the bar to aim at, and it keeps no
    // settings of its own, so taking it out and back is the sure way.
    var inputs = p.widgets("org.wildos.inputindicator");
    inputs.forEach(function (w) {
        w.remove();
    });
    // A widget dropped at the very start of another goes just before it:
    // its left edge on a bar along the top or bottom, its top on one down
    // the side. The size has to be given too, or the position is ignored
    // (taskbar-updates.js).
    var g = settings[0].geometry;
    var vertical = p.formFactor === "vertical";
    var added = ["org.wildos.phone"];
    if (inputs.length > 0) {
        added.push("org.wildos.inputindicator");
    }
    added.forEach(function (name) {
        var item = vertical
            ? p.addWidget(name, g.x + g.width / 2, g.y + 1, g.width, 27)
            : p.addWidget(name, g.x + 1, g.y + g.height / 2, 27, g.height);
        if (item) {
            // Locked like the rest of the bar (see the layout).
            item.currentConfigGroup = [];
            item.writeConfig("immutability", 2);
            item.locked = true;
        }
    });
    p.locked = locked;
}
