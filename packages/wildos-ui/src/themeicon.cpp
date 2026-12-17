#include "themeicon.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPainter>
#include <QPixmap>
#include <QQuickWindow>
#include <QUrl>

#include <array>
#include <dlfcn.h>

namespace
{
// Visible bounds as a share of the icon's square, per icon. Measuring means
// drawing the icon once and reading its alpha, so it is done once per icon
// for the whole process, not once per item.
QHash<QString, QRectF> &boundsCache()
{
    static QHash<QString, QRectF> cache;
    return cache;
}

// Each window paints on its own render thread, so two can measure at once.
QMutex &boundsLock()
{
    static QMutex lock;
    return lock;
}

bool hasInk(const QImage &image)
{
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) > 0) {
                return true;
            }
        }
    }
    return false;
}

// Under Plasma every theme icon is drawn by KIconLoader, which keeps what it
// read for each name and size, including a failed read: if an icon's file is
// being replaced by an update at that moment, the icon stays an empty square
// in that process until its cache happens to drop the entry. Starting the
// loader afresh is what Plasma itself does when the icon theme changes. It is
// looked up in the libraries already loaded rather than linked, because
// outside Plasma Qt's own loader is used, which keeps no failed reads.
void freshIconLoader()
{
    static QElapsedTimer last;
    if (last.isValid() && last.elapsed() < 1000) {
        return;
    }
    last.start();
    void *library = dlopen("libKF6IconThemes.so.6", RTLD_NOW | RTLD_NOLOAD);
    if (!library) {
        return;
    }
    using Global = QObject *(*)();
    if (auto global = reinterpret_cast<Global>(dlsym(library, "_ZN11KIconLoader6globalEv"))) {
        QMetaObject::invokeMethod(global(), "newIconLoader", Qt::DirectConnection);
    }
    dlclose(library);
}

// An update replaces a file in well under a second, but a whole upgrade can
// keep a package's icons in flux for a while.
constexpr std::array retryDelays{1000, 3000, 10000, 30000, 60000};

// The icon drawn centred in a square, as the item shows it; an icon that is
// not square keeps its shape inside.
QImage renderSquare(const QIcon &icon, int side, qreal dpr)
{
    QImage canvas(QSize(side, side) * dpr, QImage::Format_ARGB32_Premultiplied);
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::transparent);
    const QPixmap pixmap = icon.pixmap(QSize(side, side), dpr);
    const QSizeF drawn = QSizeF(pixmap.size()) / pixmap.devicePixelRatio();
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(QRectF((side - drawn.width()) / 2, (side - drawn.height()) / 2, drawn.width(), drawn.height()), pixmap,
                       QRectF(pixmap.rect()));
    return canvas;
}
}

ThemeIcon::ThemeIcon(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setImplicitSize(24, 24);
    setAntialiasing(true);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &ThemeIcon::reload);
}

void ThemeIcon::setName(const QString &name)
{
    if (m_name != name) {
        m_name = name;
        resolve();
    }
}

void ThemeIcon::setFallback(const QString &fallback)
{
    if (m_fallback != fallback) {
        m_fallback = fallback;
        resolve();
    }
}

void ThemeIcon::setSource(const QVariant &source)
{
    m_source = source;
    resolve();
}

void ThemeIcon::setTrim(bool trim)
{
    if (m_trim != trim) {
        m_trim = trim;
        Q_EMIT trimChanged();
        update();
    }
}

void ThemeIcon::setContentScale(qreal scale)
{
    scale = qBound(0.1, scale, 1.0);
    if (!qFuzzyCompare(m_contentScale, scale)) {
        m_contentScale = scale;
        Q_EMIT trimChanged();
        update();
    }
}

QIcon ThemeIcon::iconFor(const QString &name) const
{
    // A name may carry its own fallbacks, "x-office-spreadsheet,text-x-generic",
    // the form the Files menus and models already use.
    const QStringList names = name.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (QString source : names) {
        source = source.trimmed();
        if (source.startsWith(QLatin1String("file:"))) {
            source = QUrl(source).toLocalFile();
        }
        QIcon icon;
        if (source.startsWith(QLatin1Char('/'))) {
            if (QFileInfo::exists(source)) {
                icon = QIcon(source);
            }
        } else {
            icon = QIcon::fromTheme(source);
        }
        if (!icon.isNull()) {
            return icon;
        }
    }
    return {};
}

void ThemeIcon::resolve()
{
    m_icon = QIcon();
    m_key.clear();
    m_blank = false;
    m_retries = 0;
    m_retry.stop();
    switch (m_source.metaType().id()) {
    case QMetaType::QIcon:
        m_icon = m_source.value<QIcon>();
        m_key = m_icon.name().isEmpty() ? QStringLiteral("#%1").arg(m_icon.cacheKey()) : m_icon.name();
        break;
    case QMetaType::QImage:
        m_icon = QIcon(QPixmap::fromImage(m_source.value<QImage>()));
        m_key = QStringLiteral("#%1").arg(m_icon.cacheKey());
        break;
    case QMetaType::QPixmap:
        m_icon = QIcon(m_source.value<QPixmap>());
        m_key = QStringLiteral("#%1").arg(m_icon.cacheKey());
        break;
    case QMetaType::QUrl:
        m_icon = iconFor(m_source.toUrl().toString());
        m_key = m_source.toUrl().toString();
        break;
    case QMetaType::QString:
        m_icon = iconFor(m_source.toString());
        m_key = m_source.toString();
        break;
    default:
        break;
    }
    if (m_icon.isNull()) {
        m_icon = iconFor(m_name);
        m_key = m_name;
    }
    if (m_icon.isNull() && !m_fallback.isEmpty()) {
        m_icon = QIcon::fromTheme(m_fallback);
        m_key = m_fallback;
    }
    Q_EMIT nameChanged();
    update();
}

QRectF ThemeIcon::visibleBounds(bool *blank)
{
    const QRectF whole(0, 0, 1, 1);
    *blank = false;
    if (m_key.isEmpty()) {
        return whole;
    }
    {
        QMutexLocker locker(&boundsLock());
        const auto &cache = boundsCache();
        const auto found = cache.constFind(m_key);
        if (found != cache.constEnd()) {
            return *found;
        }
    }
    // Faint shadows and glows at the edge do not count as the icon.
    constexpr int side = 128;
    constexpr int threshold = 24;
    const QImage image = renderSquare(m_icon, side, 1.0).convertToFormat(QImage::Format_ARGB32);
    int left = side, top = side, right = -1, bottom = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) > threshold) {
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
    }
    // Measured from a failed load, the bounds would hold for the whole
    // process and leave the icon wrongly sized once it does load.
    if (!hasInk(image)) {
        *blank = true;
        return whole;
    }
    const QRectF bounds = right < left ? whole
                                       : QRectF(qreal(left) / side, qreal(top) / side, qreal(right - left + 1) / side, qreal(bottom - top + 1) / side);
    QMutexLocker locker(&boundsLock());
    boundsCache().insert(m_key, bounds);
    return bounds;
}

void ThemeIcon::afterPaint(bool blank)
{
    m_blank = blank;
    if (!blank) {
        m_retries = 0;
        m_retry.stop();
        return;
    }
    if (!m_retry.isActive() && m_retries < int(retryDelays.size())) {
        m_retry.start(retryDelays[m_retries++]);
    }
}

void ThemeIcon::reload()
{
    freshIconLoader();
    {
        QMutexLocker locker(&boundsLock());
        boundsCache().remove(m_key);
    }
    update();
}

void ThemeIcon::itemChange(ItemChange change, const ItemChangeData &data)
{
    // Once the timed retries are used up, an icon still blank is tried again
    // each time it is shown, so opening Start again brings it back.
    if (change == ItemSceneChange) {
        disconnect(m_windowShown);
        if (data.window) {
            m_windowShown = connect(data.window, &QWindow::visibleChanged, this, [this](bool shown) {
                if (shown && m_blank) {
                    m_retries = 0;
                    reload();
                }
            });
        }
    } else if (change == ItemVisibleHasChanged && data.boolValue && m_blank) {
        m_retries = 0;
        reload();
    }
    QQuickPaintedItem::itemChange(change, data);
}

void ThemeIcon::paint(QPainter *painter)
{
    if (m_icon.isNull() || width() <= 0 || height() <= 0) {
        return;
    }
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    painter->setRenderHint(QPainter::SmoothPixmapTransform);

    // paint() runs on the render thread; the retry belongs to the item's.
    const auto report = [this](bool blank) {
        QMetaObject::invokeMethod(
            this,
            [this, blank] {
                afterPaint(blank);
            },
            Qt::QueuedConnection);
    };

    if (!m_trim) {
        const QSize logical{int(width()), int(height())};
        const QPixmap pixmap = m_icon.pixmap(logical, dpr);
        const QSizeF drawn = QSizeF(pixmap.size()) / pixmap.devicePixelRatio();
        const QRectF target((width() - drawn.width()) / 2, (height() - drawn.height()) / 2, drawn.width(), drawn.height());
        painter->drawPixmap(target, pixmap, QRectF(pixmap.rect()));
        report(pixmap.isNull() || !hasInk(pixmap.toImage()));
        return;
    }

    // The visible part fills the box's height (contentScale of the item) and
    // sits in its centre, so a row of icons shares one height whatever each
    // file's shape: fitting both ways left wide icons, like a folder, shorter
    // than tall ones. A very wide icon may run up to a quarter past the box
    // before it is held to that width. The whole icon is drawn as large as
    // that needs, so it is rendered sharp at that size rather than stretched.
    bool blankBounds = false;
    const QRectF bounds = visibleBounds(&blankBounds);
    const qreal boxW = width() * m_contentScale;
    const qreal boxH = height() * m_contentScale;
    const qreal full = qMin(boxW * 1.25 / bounds.width(), boxH / bounds.height());
    // Worked out in screen pixels: the icon is rasterised once at the size
    // it is shown and drawn on whole pixels, unscaled. Drawing it a fraction
    // larger or a fraction of a pixel along resampled the finished picture
    // and softened every edge in it.
    const int side = qMax(1, qRound(full * dpr));
    const QImage image = renderSquare(m_icon, side, 1.0);
    const QPointF centre = bounds.center() * side;
    const QPoint topLeft(qRound(width() * dpr / 2 - centre.x()), qRound(height() * dpr / 2 - centre.y()));
    painter->save();
    painter->scale(1 / dpr, 1 / dpr);
    painter->drawImage(topLeft, image);
    painter->restore();
    report(blankBounds || !hasInk(image));
}
