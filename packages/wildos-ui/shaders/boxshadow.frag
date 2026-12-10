#version 440

// BoxShadow.qml: MultiEffect's drop shadow of a rounded rectangle, worked out
// here instead of blurred in offscreen textures, and the rectangle itself
// laid over it the way MultiEffect blends its source onto the shadow.
//
// MultiEffect blurs its source into up to five textures, each half the size
// of the one before, and mixes them by weights from shadowBlur and blurMax.
// Each texture is close to a Gaussian blur of the source with a sigma that
// doubles from one to the next, so the shadow here is the same weighted sum
// of Gaussian blurs of the rectangle, each in closed form across a row
// (erf) and summed over a few rows.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    // This item: the rectangle with blurMax on every side.
    vec2 itemSize;
    // The rectangle's centre and half size, and its corner radius.
    vec2 centre;
    vec2 halfSize;
    float radius;
    float borderWidth;
    vec4 surfaceColor;
    vec4 borderColor;
    // MultiEffect blends its shadow colour without premultiplying it, so a
    // coloured glow adds its full colour: the colour comes in opaque and
    // its alpha apart.
    vec4 shadowRgb;
    float shadowAlpha;
    vec2 offset;
    float spread;
    // The alphas of the fill and the border that cast the shadow, and how
    // far in the blurred shape sits so a faint border counts for less than
    // the fill.
    float castFill;
    float castBorder;
    float castInset;
    // MultiEffect's texture sizes are rounded up, which scales each blur
    // by a little less than one, separately across and down.
    vec2 blurScale;
    // The weight of the sharp source, then of each blur.
    vec4 weightsA;
    vec2 weightsB;
    // 1 to draw only outside the rectangle, every pixel it touches left
    // clear, as MultiEffect's inverted mask of the same shape leaves it.
    float cutOut;
};

// Abramowitz and Stegun 7.1.27, good to 5e-4.
vec2 erf2(vec2 x)
{
    vec2 s = sign(x);
    vec2 a = abs(x);
    vec2 t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

float roundedBoxDistance(vec2 p, vec2 h, float r)
{
    vec2 q = abs(p) - h + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// How much of a Gaussian blur (sigma s, per axis) of the rounded box of half
// size h and radius r reaches the point p, measured from the box's centre.
float blurredBox(vec2 p, vec2 h, float r, vec2 s)
{
    float low = p.y - h.y;
    float high = p.y + h.y;
    float start = clamp(-3.0 * s.y, low, high);
    float end = clamp(3.0 * s.y, low, high);
    if (end <= start)
        return 0.0;
    const int rows = 6;
    float stepY = (end - start) / float(rows);
    float y = start + 0.5 * stepY;
    float k = 0.70710678 / s.x;
    float sum = 0.0;
    for (int i = 0; i < rows; ++i) {
        float row = p.y - y;
        float d = min(h.y - r - abs(row), 0.0);
        float half_ = h.x - r + sqrt(max(0.0, r * r - d * d));
        vec2 e = erf2((p.x + vec2(half_, -half_)) * k);
        float g = exp(-0.5 * (y * y) / (s.y * s.y));
        sum += 0.5 * (e.x - e.y) * g;
        y += stepY;
    }
    return sum * stepY * 0.39894228 / s.y;
}

void main()
{
    vec2 p = qt_TexCoord0 * itemSize;
    // The size of a device pixel in item units, for edges and for how much
    // finer MultiEffect's textures are on a high density screen.
    float px = max(0.5 * (fwidth(p.x) + fwidth(p.y)), 1e-4);

    // The rectangle as drawn: fill inside the border, coverage across one
    // device pixel at each edge, as Rectangle antialiases, and the border
    // a whole number of device pixels wide, as Rectangle's pixelAligned
    // border is.
    float border = floor(borderWidth / px + 0.5) * px;
    vec2 local = p - centre;
    float outer = clamp(0.5 - roundedBoxDistance(local, halfSize, radius) / px, 0.0, 1.0);
    vec2 innerHalf = max(halfSize - border, vec2(0.0));
    float innerRadius = max(radius - border, 0.0);
    float inner = border > 0.0
        ? clamp(0.5 - roundedBoxDistance(local, innerHalf, innerRadius) / px, 0.0, 1.0)
        : 1.0;
    vec4 surface = mix(borderColor, surfaceColor, inner) * outer;

    // MultiEffect reads its shadow from textures that stop at its own edge,
    // so beyond it the shadow carries on as it is at the edge.
    vec2 q = clamp(p - offset, vec2(0.0), itemSize) - centre;
    vec2 shadowHalf = halfSize + spread;
    float shadowRadius = radius > 0.0 ? max(radius + spread, 0.0) : 0.0;

    float shade = 0.0;
    if (weightsA.x > 0.0) {
        float o = clamp(0.5 - roundedBoxDistance(q, shadowHalf, shadowRadius) / px, 0.0, 1.0);
        float i = border > 0.0
            ? clamp(0.5 - roundedBoxDistance(q, max(shadowHalf - border, vec2(0.0)), max(shadowRadius - border, 0.0)) / px, 0.0, 1.0)
            : 1.0;
        shade += weightsA.x * o * mix(castBorder, castFill, i) / castFill;
    }
    vec2 castHalf = max(shadowHalf - castInset, vec2(0.0));
    float castRadius = max(shadowRadius - castInset, 0.0);
    // Measured against MultiEffect at 1x and 2.25x: the blurs come out a
    // little tighter on finer textures.
    float density = sqrt(0.808 + 0.192 * px * px);
    vec2 sigma = blurScale * density;
    if (weightsA.y > 0.0)
        shade += weightsA.y * blurredBox(q, castHalf, castRadius, 1.95 * sigma);
    if (weightsA.z > 0.0)
        shade += weightsA.z * blurredBox(q, castHalf, castRadius, 3.88 * sigma);
    if (weightsA.w > 0.0)
        shade += weightsA.w * blurredBox(q, castHalf, castRadius, 8.15 * sigma);
    if (weightsB.x > 0.0)
        shade += weightsB.x * blurredBox(q, castHalf, castRadius, 16.5 * sigma);
    if (weightsB.y > 0.0)
        shade += weightsB.y * blurredBox(q, castHalf, castRadius, 31.9 * sigma);
    shade = clamp(shade * castFill, 0.0, 1.0);

    // MultiEffect's blend: the source over the shadow, the source itself
    // thinned where the shadow shows through it.
    float a = min(1.0, surface.a + (1.0 - surface.a) * (1.0 - shade));
    vec4 shadowColor = vec4(shadowRgb.rgb, shadowAlpha);
    float keep = cutOut > 0.5 && outer > 0.0 ? 0.0 : 1.0;
    fragColor = mix(shadowColor, surface, a) * (keep * qt_Opacity);
}
