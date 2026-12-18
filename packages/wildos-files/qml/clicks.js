.pragma library

// With one click to open, the second click of a habitual double click
// lands in the folder just opened, on whatever is now under the pointer.
// The time of the last opening is shared by every view, so that click is
// let go instead of opening a second item.
let openedAt = 0;

function opened() {
    openedAt = Date.now();
}

function tooSoon(interval) {
    return Date.now() - openedAt < interval;
}
