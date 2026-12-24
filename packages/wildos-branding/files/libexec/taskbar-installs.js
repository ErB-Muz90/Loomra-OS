// Puts the install ring on a taskbar made before it existed, just left of
// the security chip. New accounts get it from the Loomra OS layout, and a
// taskbar that has it already, or has no security chip to sit beside, is
// left alone. taskbar-items runs this once per account, on a running shell.
panels().forEach(function (p) {
    var chips = p.widgets("org.wildos.protected");
    if (chips.length === 0 || p.widgets("org.wildos.installs").length > 0) {
        return;
    }
    var chip = chips[0].geometry;
    // As for the camera and microphone lights (taskbar-lights.js): a
    // widget dropped near the right end of the one before the chip lands
    // just after it, so just before the chip.
    var before = null;
    var all = p.widgets();
    for (var i = 0; i < all.length; i++) {
        var g = all[i].geometry;
        if (g.x + g.width <= chip.x + 2 && (before === null || g.x + g.width > before.x + before.width)) {
            before = g;
        }
    }
    if (before === null) {
        return;
    }
    var locked = p.locked;
    p.locked = false;
    var x = before.x + before.width - Math.min(12, before.width / 4);
    var item = p.addWidget("org.wildos.installs", x, chip.y + chip.height / 2, 44, chip.height);
    if (item) {
        item.currentConfigGroup = [];
        item.writeConfig("immutability", 2);
        item.locked = true;
    }
    p.locked = locked;
});
