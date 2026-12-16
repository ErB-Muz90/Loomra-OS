#pragma once

#include <QColor>
#include <QImage>

#include <algorithm>
#include <cmath>

// Designed mail turned dark the way Outlook's dark mode does it: light
// backgrounds go dark and dark ink goes light, each keeping its hue, while
// colours already dark enough (a navy header, a brand button) stay as
// they are. Lightness is turned over in OKLab, where equal steps look
// equal, so a pale yellow card stays a yellow card, only dark.
namespace DarkMail
{
struct Lch {
    double l = 0;
    double c = 0;
    double h = 0;
};

inline double toLinear(double v)
{
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

inline double fromLinear(double v)
{
    return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
}

inline double luminance(const QColor &c)
{
    return 0.2126 * toLinear(c.redF()) + 0.7152 * toLinear(c.greenF()) + 0.0722 * toLinear(c.blueF());
}

// WCAG 2 contrast ratio, 1 to 21.
inline double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

inline Lch toLch(const QColor &c)
{
    const double r = toLinear(c.redF());
    const double g = toLinear(c.greenF());
    const double b = toLinear(c.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    const double A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double B = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    return {L, std::hypot(A, B), std::atan2(B, A)};
}

// Linear sRGB, which may fall outside 0..1 when the colour can't be shown.
inline void lchToLinear(const Lch &p, double rgb[3])
{
    const double A = p.c * std::cos(p.h);
    const double B = p.c * std::sin(p.h);
    const double l = std::pow(p.l + 0.3963377774 * A + 0.2158037573 * B, 3);
    const double m = std::pow(p.l - 0.1055613458 * A - 0.0638541728 * B, 3);
    const double s = std::pow(p.l - 0.0894841775 * A - 1.2914855480 * B, 3);
    rgb[0] = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    rgb[1] = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    rgb[2] = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
}

// Back to sRGB. A colour the screen can't show loses chroma, not
// lightness or hue, until it can.
inline QColor fromLch(Lch p, double alpha)
{
    p.l = std::clamp(p.l, 0.0, 1.0);
    const auto inGamut = [](const double rgb[3]) {
        constexpr double e = 1e-4;
        return rgb[0] >= -e && rgb[0] <= 1 + e && rgb[1] >= -e && rgb[1] <= 1 + e && rgb[2] >= -e && rgb[2] <= 1 + e;
    };
    double rgb[3];
    lchToLinear(p, rgb);
    if (!inGamut(rgb)) {
        double lo = 0;
        double hi = p.c;
        for (int i = 0; i < 16; i++) {
            const double mid = (lo + hi) / 2;
            lchToLinear({p.l, mid, p.h}, rgb);
            (inGamut(rgb) ? lo : hi) = mid;
        }
        lchToLinear({p.l, lo, p.h}, rgb);
    }
    const auto channel = [](double v) {
        return std::clamp(fromLinear(std::clamp(v, 0.0, 1.0)), 0.0, 1.0);
    };
    return QColor::fromRgbF(float(channel(rgb[0])), float(channel(rgb[1])), float(channel(rgb[2])), float(alpha));
}

// Below this lightness a background is already dark enough to keep, and
// ink is dark enough to turn light.
constexpr double pivot = 0.6;

// Vivid colours are kept up to a higher lightness: an orange or teal
// button is the sender's brand, not their paper.
inline double backPivot(const Lch &p)
{
    return pivot + std::min(p.c, 0.15) / 0.15 * 0.25;
}
// The lightest ink gets: black text becomes a soft white, as Outlook's.
constexpr double inkTop = 0.94;

// A background colour on the dark sheet. White and near-white become the
// pane itself (surface), lighter tints land just above it in step, so a
// grey card on a white page is still a card.
inline QColor background(const QColor &c, const QColor &surface)
{
    const Lch p = toLch(c);
    const double keep = backPivot(p);
    if (p.l < keep) {
        return c;
    }
    if (p.l >= 0.975 && p.c < 0.02) {
        QColor s = surface;
        s.setAlphaF(c.alphaF());
        return s;
    }
    const double floor = toLch(surface).l;
    const double t = (1 - p.l) / (1 - keep);
    const double l = floor + t * (keep - floor);
    // The same chroma looks louder once dark, so it eases off with the
    // lightness.
    return fromLch({l, p.c * std::sqrt(l / p.l), p.h}, c.alphaF());
}

// Ink turned over: dark text becomes light, light text (already on a dark
// part of the design) stays.
inline QColor foreground(const QColor &c)
{
    const Lch p = toLch(c);
    if (p.l >= pivot) {
        return c;
    }
    return fromLch({inkTop - (p.l / pivot) * (inkTop - pivot), p.c, p.h}, c.alphaF());
}

// Dark rules turn light like ink; light ones (dividers on a white page)
// darken like the page so they stay as quiet as they were.
inline QColor line(const QColor &c, const QColor &surface)
{
    return toLch(c).l >= pivot ? background(c, surface) : foreground(c);
}

// Whichever of the sender's ink and its turned-over twin stands out more
// against what is behind it now. Black on a white card turns light with
// the card; black on a yellow button the dark sheet kept stays black.
inline QColor ink(const QColor &c, const QColor &behind)
{
    const QColor turned = foreground(c);
    return contrast(turned, behind) >= contrast(c, behind) ? turned : c;
}

// The nearest colour of the same hue with at least the given contrast
// against what is behind it, moving away from it: light ink lighter, dark
// ink darker, so white on a brand button is never flipped to black.
inline QColor legible(const QColor &text, const QColor &behind, double ratio)
{
    if (text.alpha() == 0 || contrast(text, behind) >= ratio) {
        return text;
    }
    const Lch p = toLch(text);
    const bool lighten = luminance(text) >= luminance(behind);
    double lo = p.l;
    double hi = lighten ? 1.0 : 0.0;
    QColor best = fromLch({hi, p.c, p.h}, text.alphaF());
    if (contrast(best, behind) < ratio) {
        return best;
    }
    for (int i = 0; i < 14; i++) {
        const double mid = (lo + hi) / 2;
        const QColor c = fromLch({mid, p.c, p.h}, text.alphaF());
        if (contrast(c, behind) >= ratio) {
            hi = mid;
            best = c;
        } else {
            lo = mid;
        }
    }
    return best;
}

// A transparent picture drawn mostly in dark ink (a logo made for white
// paper), which would vanish on the dark sheet. Judged on a small copy.
inline bool needsPlate(const QImage &image)
{
    if (image.isNull() || !image.hasAlphaChannel()) {
        return false;
    }
    const QImage small = image.scaled(std::min(48, image.width()), std::min(48, image.height()), Qt::IgnoreAspectRatio, Qt::FastTransformation)
                             .convertToFormat(QImage::Format_ARGB32);
    int clear = 0;
    int solid = 0;
    int dark = 0;
    for (int y = 0; y < small.height(); y++) {
        const QRgb *row = reinterpret_cast<const QRgb *>(small.constScanLine(y));
        for (int x = 0; x < small.width(); x++) {
            const int a = qAlpha(row[x]);
            if (a < 32) {
                clear++;
            } else if (a > 160) {
                solid++;
                if (luminance(QColor::fromRgb(row[x])) < 0.08) {
                    dark++;
                }
            }
        }
    }
    const int total = small.width() * small.height();
    return total > 0 && clear * 10 >= total && solid > 0 && dark * 5 >= solid * 2;
}
}
