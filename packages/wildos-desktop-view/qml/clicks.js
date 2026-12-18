.pragma library

// With one click to open, the second click of a habitual double click
// lands wherever the first one left the pointer. The time of the last
// opening is kept for every icon on every screen, so that click is let go
// instead of opening the item again.
let openedAt = 0;

function opened() {
    openedAt = Date.now();
}

function tooSoon(interval) {
    return Date.now() - openedAt < interval;
}
