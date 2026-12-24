// Puts the input indicator on a taskbar made before it existed, just before
// Wi-Fi, sound and battery (quick settings), where Windows 11 has it. It
// takes no room until it is turned on in Settings and there is more than
// one keyboard. New accounts get it from the Loomra OS layout; a taskbar that
// has it already, or has no quick settings (the copies on other displays),
// is left alone. taskbar-items runs this once per account, on a running
// shell.
panels().forEach(function (p) {
    var settings = p.widgets("org.wildos.quicksettings");
    if (settings.length === 0 || p.widgets("org.wildos.inputindicator").length > 0) {
        return;
    }
    // The layout locks the bar, and Plasma adds nothing to a locked one.
    var locked = p.locked;
    p.locked = false;
    // A widget dropped at the very start of another goes just before it,
    // and the size has to be given too or the position is ignored
    // (taskbar-phone-place.js).
    var g = settings[0].geometry;
    var item = p.formFactor === "vertical"
        ? p.addWidget("org.wildos.inputindicator", g.x + g.width / 2, g.y + 1, g.width, 27)
        : p.addWidget("org.wildos.inputindicator", g.x + 1, g.y + g.height / 2, 27, g.height);
    if (item) {
        // Locked like the rest of the bar (see the layout).
        item.currentConfigGroup = [];
        item.writeConfig("immutability", 2);
        item.locked = true;
    }
    p.locked = locked;
});
