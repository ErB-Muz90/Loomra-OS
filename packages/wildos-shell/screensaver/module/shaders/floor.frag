#version 440

// The Loomra OS saver's floor: lines running from a point on the horizon to
// the foot of the screen, and lines across it that come towards you, closer
// together towards the horizon. Pink far away and blue up close, as the
// board strokes them. Drawn over the area below the horizon.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    float screenWidth;
    float time;
    float lineWidth;
};

void main()
{
    vec2 p = qt_TexCoord0 * size;
    // 0 at the horizon, 1 at the foot.
    float depth = p.y / size.y;
    float cx = 0.5 * size.x;

    // Lines from the horizon's middle: the i-th reaches the foot i * 10.5%
    // of the screen's width from the middle.
    float spread = screenWidth * 0.105 * max(depth, 1e-4);
    float i = (p.x - cx) / spread;
    float nearest = clamp(floor(i + 0.5), -22.0, 22.0);
    // Distance across the line, allowing for its slope.
    float slope = screenWidth * 0.105 * nearest / size.y;
    float across = abs(i - nearest) * spread / sqrt(1.0 + slope * slope);
    float radial = clamp(0.5 * lineWidth - across + 0.5, 0.0, 1.0);

    // Lines across: thirteen, at depth ((j + phase) / 13)^2.3, moving
    // towards you.
    float phase = fract(time * 0.22);
    float u = pow(depth, 1.0 / 2.3) * 13.0 - phase;
    float nearestRow = floor(u + 0.5);
    float rowDepth = pow(clamp((nearestRow + phase) / 13.0, 0.0, 1.0), 2.3);
    float rowAcross = abs(p.y - rowDepth * size.y);
    float across2 = nearestRow >= 0.0 && nearestRow <= 12.0 ? clamp(0.5 * lineWidth - rowAcross + 0.5, 0.0, 1.0) : 0.0;

    float cover = max(radial, across2);
    // The board's stroke gradient, top to foot.
    vec4 c0 = vec4(240.0, 163.0, 174.0, 0.0);
    vec4 c1 = vec4(190.0, 150.0, 220.0, 0.32);
    vec4 c2 = vec4(125.0, 151.0, 236.0, 0.55);
    vec4 c = depth < 0.25 ? mix(c0, c1, depth / 0.25) : mix(c1, c2, (depth - 0.25) / 0.75);
    float a = c.a * cover;
    fragColor = vec4(c.rgb / 255.0 * a, a) * qt_Opacity;
}
