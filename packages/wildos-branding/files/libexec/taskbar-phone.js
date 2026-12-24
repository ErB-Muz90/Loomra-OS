// Puts the phone icon on a taskbar made before it existed. It takes no room
// until a phone is linked. New accounts get it from the Loomra OS layout; a
// taskbar that has it already is left alone. taskbar-items puts
// taskbar-phone-place.js in front of this.
panels().forEach(function (p) {
    if (p.widgets("org.wildos.phone").length === 0) {
        placePhone(p);
    }
});
