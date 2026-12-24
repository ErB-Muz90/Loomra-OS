#version 440

// The Loomra OS saver's W, in glass: the board's two outlines (the W and the
// dot) filled with the logo's gradient, edged at half strength, glowing when
// the whole mark lights up, and with points of light running round them.
// The same shader draws its reflection on the floor, upside down and faint.
// Everything is measured from the outlines themselves, in the board's units
// (the W is 96 tall), so it stays sharp at any size.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    // Where the board's (0, 0) is in this item, and pixels per board unit.
    vec2 origin;
    float unit;
    // 1 for the reflection: upside down, no glow.
    float mirror;
    float strength;
    // 0 to 1, as the whole mark lights up.
    float lit;
    float time;
    // The screen's height, which the board sizes lines and glows from.
    float screenHeight;
    vec4 fillTop;
    vec4 fillMiddle;
    vec4 fillBottom;
    vec4 glowColour;
    vec4 runColour;
};

const int WN = 11;
const vec2 W[11] = vec2[](vec2(37.0, 17.0), vec2(50.34, 40.0), vec2(64.75, 64.84), vec2(79.16, 40.0), vec2(92.5, 17.0),
                          vec2(105.84, 40.0), vec2(134.26, 89.0), vec2(120.76, 112.28), vec2(92.5, 63.55), vec2(64.91, 111.12),
                          vec2(23.66, 40.0));
const int DN = 4;
const vec2 D[4] = vec2[](vec2(148.5, 17.0), vec2(162.0, 40.0), vec2(148.5, 63.0), vec2(135.0, 40.0));

// Signed distance to a closed outline, negative inside (Inigo Quilez's).
float outlineW(vec2 p)
{
    float d = dot(p - W[0], p - W[0]);
    float s = 1.0;
    for (int i = 0, j = WN - 1; i < WN; j = i, i++) {
        vec2 e = W[j] - W[i];
        vec2 w = p - W[i];
        vec2 b = w - e * clamp(dot(w, e) / dot(e, e), 0.0, 1.0);
        d = min(d, dot(b, b));
        bvec3 c = bvec3(p.y >= W[i].y, p.y < W[j].y, e.x * w.y > e.y * w.x);
        if (all(c) || all(not(c)))
            s *= -1.0;
    }
    return s * sqrt(d);
}

float outlineD(vec2 p)
{
    float d = dot(p - D[0], p - D[0]);
    float s = 1.0;
    for (int i = 0, j = DN - 1; i < DN; j = i, i++) {
        vec2 e = D[j] - D[i];
        vec2 w = p - D[i];
        vec2 b = w - e * clamp(dot(w, e) / dot(e, e), 0.0, 1.0);
        d = min(d, dot(b, b));
        bvec3 c = bvec3(p.y >= D[i].y, p.y < D[j].y, e.x * w.y > e.y * w.x);
        if (all(c) || all(not(c)))
            s *= -1.0;
    }
    return s * sqrt(d);
}

vec3 gradientAt(float y)
{
    float t = clamp((y - 17.0) / 96.0, 0.0, 1.0);
    return t < 0.5 ? mix(fillTop.rgb, fillMiddle.rgb, t / 0.5) : mix(fillMiddle.rgb, fillBottom.rgb, (t - 0.5) / 0.5);
}

// A canvas shadow is the shape blurred: across a straight edge that is the
// normal curve's tail.
float blurred(float d, float sigma)
{
    float x = d / (sigma * 1.4142136);
    // erfc by Abramowitz and Stegun 7.1.26, for x >= 0.
    float t = 1.0 / (1.0 + 0.3275911 * abs(x));
    float y = t * (0.254829592 + t * (-0.284496736 + t * (1.421413741 + t * (-1.453152027 + t * 1.061405429)))) * exp(-x * x);
    return x >= 0.0 ? 0.5 * y : 1.0 - 0.5 * y;
}

// The points of light: each runs round an outline in a lap of the given
// seconds, its trail a quarter of the way round, brightest at the head and
// rounded there. Returns light added at p.
vec3 runner(vec2 p, int which, float lap, float start, float px)
{
    int n = which == 0 ? WN : DN;
    float total = 0.0;
    for (int i = 0; i < n; ++i) {
        vec2 a = which == 0 ? W[i] : D[i];
        vec2 b = which == 0 ? W[(i + 1) % WN] : D[(i + 1) % DN];
        total += distance(a, b);
    }
    float head = mod((time / lap + start) * total, total);
    float trail = total * 0.26;
    float lineUnit = max(1.0, screenHeight / 520.0) / unit;
    float run = 0.0;
    vec3 light = vec3(0.0);
    for (int i = 0; i < n; ++i) {
        vec2 a = which == 0 ? W[i] : D[i];
        vec2 b = which == 0 ? W[(i + 1) % WN] : D[(i + 1) % DN];
        vec2 e = b - a;
        float len = length(e);
        // The trail covers [head - trail, head] round the outline; past the
        // start it carries on from the end of the last lap.
        for (int lapBack = 0; lapBack < 2; ++lapBack) {
            float hi = head + float(lapBack) * total;
            float lo = hi - trail;
            float from = max(run, lo);
            float to = min(run + len, hi);
            if (from > to) {
                continue;
            }
            float t = clamp(dot(p - a, e) / (len * len), (from - run) / len, (to - run) / len);
            float dist = distance(p, a + e * t);
            float back = hi - (run + t * len);
            float k = 1.0 - back / trail;
            float width = (1.2 + 1.6 * k) * lineUnit;
            float cover = clamp((0.5 * width - dist) / px + 0.5, 0.0, 1.0);
            vec3 c = back < trail * 3.0 / 46.0 ? vec3(1.0) : runColour.rgb;
            light = max(light, c * k * k * cover);
            if (mirror < 0.5) {
                // A soft glow round the brighter part of the trail.
                float sigma = max(screenHeight * 0.012 * k, 0.5) / unit;
                light = max(light, glowColour.rgb * k * k * 0.4 * exp(-dist * dist / (2.0 * sigma * sigma)));
            }
        }
        run += len;
    }
    return light;
}

void main()
{
    vec2 q = qt_TexCoord0 * size;
    vec2 p = (q - origin) / unit;
    if (mirror > 0.5) {
        p.y = -p.y;
    }
    float px = 1.0 / unit;

    float dW = outlineW(p);
    float dD = outlineD(p);
    float d = min(dW, dD);

    vec3 colour = vec3(0.0);
    float alpha = 0.0;

    // The glow under the glass while it is lit.
    if (mirror < 0.5 && lit > 0.0) {
        float sigma = max(screenHeight * 0.05 * lit, 0.5) / unit;
        float g = blurred(d, sigma) * strength * (0.1 + 0.9 * lit);
        colour = glowColour.rgb * g;
        alpha = g;
    }

    // The glass.
    float inside = clamp(-d / px + 0.5, 0.0, 1.0);
    float fill = inside * strength * (0.1 + 0.9 * lit);
    colour = mix(colour, gradientAt(p.y), fill);
    alpha = fill + alpha * (1.0 - fill);

    // Its edge, at half strength.
    float edgeWidth = max(1.0, screenHeight / 600.0) / unit;
    float edge = max(clamp((0.5 * edgeWidth - abs(dW)) / px + 0.5, 0.0, 1.0), clamp((0.5 * edgeWidth - abs(dD)) / px + 0.5, 0.0, 1.0));
    float e = edge * strength * 0.5;
    colour = mix(colour, gradientAt(p.y), e);
    alpha = e + alpha * (1.0 - e);

    // The lights, added on top.
    vec3 light = max(max(runner(p, 0, 4.2, 0.0, px), runner(p, 0, 4.2, 0.5, px)), runner(p, 1, 2.1, 0.0, px)) * strength;
    colour += light;
    alpha = max(alpha, max(light.r, max(light.g, light.b)));

    // Premultiplied, as the scene graph expects.
    fragColor = vec4(min(colour, vec3(1.0)), min(alpha, 1.0)) * qt_Opacity;
}
