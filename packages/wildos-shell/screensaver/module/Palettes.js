.pragma library

// The colour sets Aurora and Mist can use instead of the theme's. Each is six
// colours, one for each drifting disc. "wildos" is the board's own: the
// logo's blues with its pink.
var sets = {
    wildos: {
        dark: [[47, 98, 216], [111, 143, 240], [154, 180, 255], [150, 110, 220], [240, 163, 174], [40, 150, 190]],
        light: [[176, 200, 255], [244, 176, 188], [204, 186, 246], [168, 222, 236], [255, 220, 184], [150, 178, 240]]
    },
    sunset: {
        dark: [[236, 96, 64], [250, 150, 70], [214, 70, 120], [150, 60, 150], [255, 196, 110], [120, 50, 110]],
        light: [[255, 196, 170], [255, 214, 160], [250, 180, 200], [222, 186, 236], [255, 228, 184], [244, 170, 160]]
    },
    ocean: {
        dark: [[20, 110, 170], [40, 170, 190], [70, 200, 210], [30, 80, 160], [110, 220, 200], [20, 60, 120]],
        light: [[168, 214, 236], [176, 232, 232], [196, 222, 250], [160, 200, 240], [200, 240, 226], [180, 206, 236]]
    },
    forest: {
        dark: [[40, 140, 90], [90, 180, 100], [160, 200, 90], [30, 110, 110], [200, 190, 100], [20, 90, 70]],
        light: [[186, 230, 196], [214, 236, 176], [236, 236, 186], [176, 222, 214], [228, 226, 196], [196, 230, 210]]
    }
};

// The board's own colours turned round the colour wheel to the theme's
// accent: Loomra OS blue (#2f62d8) gives exactly the board's set, and another
// accent the same set in its own hue. Grey accents keep the board's.
var wildBlueHue = 222 / 360;

function fromAccent(accent, light) {
    var base = light ? sets.wildos.light : sets.wildos.dark;
    if (accent.hslHue < 0 || accent.hslSaturation < 0.12) {
        return base;
    }
    var turn = accent.hslHue - wildBlueHue;
    return base.map(function (c) {
        var x = toHsl(c);
        return hsl(((x[0] + turn) % 1 + 1) % 1, x[1], x[2]);
    });
}

function toHsl(c) {
    var r = c[0] / 255, g = c[1] / 255, b = c[2] / 255;
    var max = Math.max(r, g, b), min = Math.min(r, g, b), l = (max + min) / 2;
    if (max === min) {
        return [0, 0, l];
    }
    var d = max - min;
    var s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
    var h = max === r ? (g - b) / d + (g < b ? 6 : 0) : max === g ? (b - r) / d + 2 : (r - g) / d + 4;
    return [h / 6, s, l];
}

function hsl(h, s, l) {
    var a = s * Math.min(l, 1 - l);
    var f = function (n) {
        var k = (n + h * 12) % 12;
        return Math.round(255 * (l - a * Math.max(-1, Math.min(k - 3, 9 - k, 1))));
    };
    return [f(0), f(8), f(4)];
}

function colours(choice, accent, light) {
    var set = sets[choice];
    if (set) {
        return light ? set.light : set.dark;
    }
    return fromAccent(accent, light);
}
