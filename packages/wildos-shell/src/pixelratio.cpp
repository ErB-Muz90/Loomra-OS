#include "pixelratio.h"

void PixelRatio::setItem(QQuickItem *item)
{
    if (m_item == item) {
        return;
    }
    if (m_item) {
        disconnect(m_item, nullptr, this, nullptr);
    }
    m_item = item;
    if (m_item) {
        connect(m_item, &QQuickItem::windowChanged, this, &PixelRatio::watchWindow);
    }
    watchWindow(m_item ? m_item->window() : nullptr);
    Q_EMIT itemChanged();
}

void PixelRatio::watchWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    if (m_window) {
        m_window->removeEventFilter(this);
    }
    m_window = window;
    if (m_window) {
        // A fractional scale reaches the window after it is shown.
        m_window->installEventFilter(this);
    }
    update();
}

bool PixelRatio::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window && (event->type() == QEvent::DevicePixelRatioChange || event->type() == QEvent::Expose)) {
        update();
    }
    return false;
}

void PixelRatio::update()
{
    const qreal ratio = m_window ? m_window->devicePixelRatio() : 0;
    if (!qFuzzyCompare(ratio + 1, m_ratio + 1)) {
        m_ratio = ratio;
        Q_EMIT ratioChanged();
    }
}
