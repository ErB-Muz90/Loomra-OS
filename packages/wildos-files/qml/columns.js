.pragma library

// Details' column widths, kept the way File Explorer keeps them: each
// column has a width in pixels of its own, and the rows scroll sideways
// once the columns are wider than the window. Until Name has been sized by
// hand it takes the room the other columns leave, so a folder fills the
// window as the design has it; sizing any column fixes Name where it is,
// so the line being dragged stays under the pointer.

const starting = { col2: 180, col3: 150, size: 100 };
const addedStarting = 150;
// Name never gets narrower than this while it fills the room.
const nameFill = 240;

// The four columns Details always has share their widths across folder
// kinds (Type, Folder and File location are all the third); added columns
// go by their own ids.
function key(i, extraIds) {
    return ["name", "col2", "col3", "size"][i] ?? extraIds[i - 4];
}

function keys(count, extraIds) {
    const out = [];
    for (let i = 0; i < count; ++i) {
        out.push(key(i, extraIds));
    }
    return out;
}

function minimum(i) {
    return i === 0 ? 120 : i === 3 ? 50 : 60;
}

function nameSized(saved) {
    return (saved.name ?? 0) > 0;
}

// The width each column is drawn at, for columns with these keys in room
// pixels.
function widths(saved, columnKeys, room) {
    const w = columnKeys.map((k, i) => {
        const kept = saved[k] ?? 0;
        if (kept > 0) {
            return Math.max(minimum(i), kept);
        }
        return i === 0 ? 0 : (starting[k] ?? addedStarting);
    });
    if (w.length > 0 && w[0] === 0) {
        const others = w.reduce((a, b) => a + b, 0);
        w[0] = Math.max(nameFill, Math.floor(room - others));
    }
    return w;
}

// The widths while the line after column i is dragged dx pixels from
// where it was picked up; start is the widths at that moment.
function dragged(start, i, dx) {
    const w = start.slice();
    w[i] = Math.max(minimum(i), Math.round(start[i] + dx));
    return w;
}

// What to keep once column i has been given a new width: that width, and
// Name's as drawn if it was still filling the room.
function keep(saved, columnKeys, w, i) {
    const next = Object.assign({}, saved);
    next[columnKeys[i]] = Math.round(w[i]);
    if (i !== 0 && !nameSized(saved)) {
        next.name = Math.round(w[0]);
    }
    return next;
}
