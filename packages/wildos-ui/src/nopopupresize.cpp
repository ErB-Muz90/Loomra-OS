#include "nopopupresize.h"

#include <QCursor>

NoPopupResize::NoPopupResize(QObject *parent)
    : QObject(parent)
{
}

void NoPopupResize::componentComplete()
{
    m_item = qobject_cast<QQuickItem *>(parent());
    if (!m_item) {
        return;
    }
    connect(m_item, &QQuickItem::windowChanged, this, &NoPopupResize::apply);
    apply(m_item->window());
}

void NoPopupResize::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_item) {
        apply(m_item->window());
    }
    Q_EMIT enabledChanged();
}

void NoPopupResize::apply(QQuickWindow *window)
{
    if (!window) {
        return;
    }
    // PlasmaQuick::WindowResizeHandler is private to libplasma, so it is
    // found by name. It is made as the pop-up window's child and works only
    // as that window's event filter; with the filter gone it sets no
    // pointer and starts no resize, and Plasma never installs it again.
    // The handler itself stays, so it can be put back. Installing a filter
    // already there only moves it to the front.
    const auto children = window->findChildren<QObject *>(Qt::FindDirectChildrenOnly);
    for (QObject *child : children) {
        if (qstrcmp(child->metaObject()->className(), "PlasmaQuick::WindowResizeHandler") == 0) {
            if (m_enabled) {
                window->removeEventFilter(child);
            } else {
                window->installEventFilter(child);
            }
        }
    }
    if (!m_enabled) {
        return;
    }
    // A pointer it had already set stays on the window until reset.
    switch (window->cursor().shape()) {
    case Qt::SizeVerCursor:
    case Qt::SizeHorCursor:
    case Qt::SizeFDiagCursor:
    case Qt::SizeBDiagCursor:
        window->unsetCursor();
        break;
    default:
        break;
    }
}
