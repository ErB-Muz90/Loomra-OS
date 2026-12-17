#include "windowframe.h"

#include <KWindowEffects>
#include <KWindowShadow>

#include <QEvent>
#include <QImage>
#include <QRegion>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
// The ambient shadow is a 2px CSS blur, a sigma of 1.
constexpr double ambientSigma = 1.0;

bool insideRounded(double x, double y, const QRectF &rect, double radius)
{
    if (!rect.contains(x, y)) {
        return false;
    }
    const double cx = std::clamp(x, rect.left() + radius, rect.right() - radius);
    const double cy = std::clamp(y, rect.top() + radius, rect.bottom() - radius);
    const double dx = x - cx;
    const double dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

// How much of each pixel of a width by height grid the rounded rectangle
// covers, sampled 4 by 4 so the corners are antialiased.
std::vector<float> roundedMask(int width, int height, const QRectF &rect, double radius)
{
    std::vector<float> mask(size_t(width) * height, 0.0f);
    const int x0 = std::max(0, int(std::floor(rect.left())));
    const int x1 = std::min(width, int(std::ceil(rect.right())));
    const int y0 = std::max(0, int(std::floor(rect.top())));
    const int y1 = std::min(height, int(std::ceil(rect.bottom())));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int hits = 0;
            for (int sy = 0; sy < 4; ++sy) {
                for (int sx = 0; sx < 4; ++sx) {
                    hits += insideRounded(x + (sx + 0.5) / 4.0, y + (sy + 0.5) / 4.0, rect, radius) ? 1 : 0;
                }
            }
            mask[size_t(y) * width + x] = hits / 16.0f;
        }
    }
    return mask;
}

// A Gaussian blur of the mask, one axis at a time. Each tap is the
// Gaussian's integral over its pixel rather than its value at the centre,
// which stays accurate for the ambient layer's sigma of 1.
std::vector<float> blurred(const std::vector<float> &mask, int width, int height, double sigma)
{
    const int reach = std::max(1, int(std::ceil(3.0 * sigma)));
    const double k = sigma * std::sqrt(2.0);
    std::vector<float> kernel(2 * reach + 1);
    for (int i = -reach; i <= reach; ++i) {
        kernel[i + reach] = float(0.5 * (std::erf((i + 0.5) / k) - std::erf((i - 0.5) / k)));
    }
    std::vector<float> rows(mask.size(), 0.0f);
    for (int y = 0; y < height; ++y) {
        const float *in = mask.data() + size_t(y) * width;
        float *out = rows.data() + size_t(y) * width;
        for (int x = 0; x < width; ++x) {
            float sum = 0.0f;
            for (int i = std::max(-reach, -x); i <= std::min(reach, width - 1 - x); ++i) {
                sum += kernel[i + reach] * in[x + i];
            }
            out[x] = sum;
        }
    }
    std::vector<float> result(mask.size(), 0.0f);
    for (int y = 0; y < height; ++y) {
        float *out = result.data() + size_t(y) * width;
        for (int i = std::max(-reach, -y); i <= std::min(reach, height - 1 - y); ++i) {
            const float w = kernel[i + reach];
            const float *in = rows.data() + size_t(y + i) * width;
            for (int x = 0; x < width; ++x) {
                out[x] += w * in[x];
            }
        }
    }
    return result;
}

QRegion roundedRegion(const QSize &size, int radius)
{
    if (radius <= 0) {
        return QRegion(QRect(QPoint(0, 0), size));
    }
    QRegion region(QRect(0, radius, size.width(), size.height() - 2 * radius));
    for (int row = 0; row < radius; ++row) {
        const double dy = radius - row - 0.5;
        const int inset = int(std::ceil(radius - std::sqrt(std::max(0.0, double(radius * radius) - dy * dy))));
        region += QRect(inset, row, size.width() - 2 * inset, 1);
        region += QRect(inset, size.height() - 1 - row, size.width() - 2 * inset, 1);
    }
    return region;
}

KWindowShadowTile::Ptr tile(const QImage &image, const QRect &area)
{
    auto t = KWindowShadowTile::Ptr::create();
    t->setImage(image.copy(area));
    t->create();
    return t;
}
}

WindowFrame::WindowFrame(QObject *parent)
    : QObject(parent)
{
    m_blurAvailable = KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
}

WindowFrame::~WindowFrame() = default;

void WindowFrame::setWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    if (m_window) {
        disconnect(m_window, nullptr, this, nullptr);
        m_window->removeEventFilter(this);
    }
    m_window = window;
    if (m_window) {
        m_window->installEventFilter(this);
        connect(m_window, &QWindow::visibleChanged, this, &WindowFrame::schedule);
        connect(m_window, &QWindow::widthChanged, this, &WindowFrame::schedule);
        connect(m_window, &QWindow::heightChanged, this, &WindowFrame::schedule);
        connect(m_window, &QWindow::windowStateChanged, this, &WindowFrame::schedule);
    }
    Q_EMIT changed();
    schedule();
}

void WindowFrame::setRadius(int radius)
{
    if (m_radius != radius) {
        m_radius = radius;
        dropShadow();
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setShadow(bool on)
{
    if (m_shadowOn != on) {
        m_shadowOn = on;
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setShadowColor(const QColor &colour)
{
    if (m_shadowColour != colour) {
        m_shadowColour = colour;
        m_shadowStale = true;
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setShadowOffset(int offset)
{
    offset = std::max(0, offset);
    if (m_shadowOffset != offset) {
        m_shadowOffset = offset;
        m_shadowStale = true;
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setShadowSoftness(qreal sigma)
{
    sigma = std::max<qreal>(0.5, sigma);
    if (!qFuzzyCompare(m_shadowSigma, sigma)) {
        m_shadowSigma = sigma;
        m_shadowStale = true;
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setAmbientColor(const QColor &colour)
{
    if (m_ambientColour != colour) {
        m_ambientColour = colour;
        m_shadowStale = true;
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::setBlur(bool on)
{
    if (m_blurOn != on) {
        m_blurOn = on;
        m_blurSize = {};
        Q_EMIT changed();
        schedule();
    }
}

void WindowFrame::recheck()
{
    const bool available = KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
    if (available != m_blurAvailable) {
        m_blurAvailable = available;
        m_blurSize = {};
        Q_EMIT blurAvailableChanged();
        schedule();
    }
}

void WindowFrame::toggleMaximised()
{
    if (!m_window) {
        return;
    }
    if (m_window->windowStates() & Qt::WindowMaximized) {
        m_window->showNormal();
    } else {
        m_window->showMaximized();
    }
}

bool WindowFrame::eventFilter(QObject *watched, QEvent *event)
{
    // Shadows and blur belong to the surface; a recreated surface (hidden
    // and shown again, moved to another screen) starts without them.
    if (watched == m_window && event->type() == QEvent::PlatformSurface) {
        dropShadow();
        m_blurSize = {};
        schedule();
    }
    return QObject::eventFilter(watched, event);
}

void WindowFrame::dropShadow()
{
    if (m_shadow) {
        m_shadow->destroy();
        delete m_shadow;
        m_shadow = nullptr;
    }
}

// Resizing sends a burst of size changes; one update per event loop pass is
// plenty for the compositor.
void WindowFrame::schedule()
{
    if (m_pending) {
        return;
    }
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        apply();
    });
}

void WindowFrame::apply()
{
    if (!m_window) {
        return;
    }
    const bool full = m_window->windowStates() & (Qt::WindowMaximized | Qt::WindowFullScreen);
    if (full != m_maximised) {
        m_maximised = full;
        Q_EMIT maximisedChanged();
    }
    if (!m_window->isVisible() || !m_window->handle()) {
        return;
    }
    applyShadow(full);
    applyBlur(full);
}

void WindowFrame::applyShadow(bool full)
{
    if (!m_shadowOn || full) {
        dropShadow();
        return;
    }
    if (m_shadow && m_shadow->window() == m_window && m_shadow->isCreated() && !m_shadowStale) {
        return;
    }
    m_shadowStale = false;

    // The drop shadow has faded to nothing two sigmas out.
    const int shadowOffset = m_shadowOffset;
    const double shadowSigma = m_shadowSigma;
    const int shadowReach = std::max(int(std::ceil(2.0 * shadowSigma)), shadowOffset + 3);
    const int r = m_radius;
    const int padLeft = shadowReach;
    const int padRight = shadowReach;
    const int padTop = shadowReach - shadowOffset;
    const int padBottom = shadowReach + shadowOffset;
    // A reference window wide enough that its far edges add nothing to the
    // pieces cut from the near ones.
    const int side = 2 * (shadowReach + r) + 1;
    const int width = padLeft + side + padRight;
    const int height = padTop + side + padBottom;
    const QRectF windowRect(padLeft, padTop, side, side);
    const double peak = m_shadowColour.alphaF();
    const double ambientPeak = m_ambientColour.alphaF();

    // Both layers are cast by the rounded window, not its bounding box:
    // a square caster fills the cut corners with shadow and draws a square
    // corner round the rounded one.
    const std::vector<float> dropCaster = roundedMask(width, height, windowRect.translated(0, shadowOffset), r);
    const std::vector<float> drop = blurred(dropCaster, width, height, shadowSigma);
    std::vector<float> ambient;
    if (ambientPeak > 0) {
        ambient = blurred(roundedMask(width, height, windowRect, r), width, height, ambientSigma);
    }

    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < height; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        const double cy = y + 0.5;
        for (int x = 0; x < width; ++x) {
            const double cx = x + 0.5;
            // Nothing under the window itself: the glass is translucent and
            // a shadow beneath it would muddy it.
            if (insideRounded(cx, cy, windowRect, r)) {
                line[x] = 0;
                continue;
            }
            const size_t i = size_t(y) * width + x;
            const double a = peak * drop[i];
            const double b = ambient.empty() ? 0.0 : ambientPeak * ambient[i];
            // The drop shadow over the ambient one, premultiplied.
            const double under = b * (1.0 - a);
            const double alpha = a + under;
            const auto channel = [&](int key, int tight) {
                return std::clamp(int(std::lround(key * a + tight * under)), 0, 255);
            };
            line[x] = qRgba(channel(m_shadowColour.red(), m_ambientColour.red()), channel(m_shadowColour.green(), m_ambientColour.green()),
                            channel(m_shadowColour.blue(), m_ambientColour.blue()), std::clamp(int(std::lround(alpha * 255.0)), 0, 255));
        }
    }

    const int midX = padLeft + side / 2;
    const int midY = padTop + side / 2;
    const int right = padLeft + side;
    const int bottom = padTop + side;

    if (!m_shadow) {
        m_shadow = new KWindowShadow(this);
    } else {
        m_shadow->destroy();
    }
    m_shadow->setTopLeftTile(tile(image, QRect(0, 0, padLeft + r, padTop + r)));
    m_shadow->setTopTile(tile(image, QRect(midX, 0, 1, padTop)));
    m_shadow->setTopRightTile(tile(image, QRect(right - r, 0, padRight + r, padTop + r)));
    m_shadow->setRightTile(tile(image, QRect(right, midY, padRight, 1)));
    m_shadow->setBottomRightTile(tile(image, QRect(right - r, bottom - r, padRight + r, padBottom + r)));
    m_shadow->setBottomTile(tile(image, QRect(midX, bottom, 1, padBottom)));
    m_shadow->setBottomLeftTile(tile(image, QRect(0, bottom - r, padLeft + r, padBottom + r)));
    m_shadow->setLeftTile(tile(image, QRect(0, midY, padLeft, 1)));
    m_shadow->setPadding(QMargins(padLeft, padTop, padRight, padBottom));
    m_shadow->setWindow(m_window);
    m_shadow->create();
}

void WindowFrame::applyBlur(bool full)
{
    const bool on = m_blurOn && m_blurAvailable;
    const QSize size = m_window->size();
    const int radius = full ? 0 : m_radius;
    if (on && size == m_blurSize && radius == m_blurRadius) {
        return;
    }
    KWindowEffects::enableBlurBehind(m_window, on, on ? roundedRegion(size, radius) : QRegion());
    m_blurSize = on ? size : QSize();
    m_blurRadius = radius;
}
