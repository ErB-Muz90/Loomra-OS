#include "tabdrag.h"
#include "app.h"

#include <KWindowSystem>
#include <QCursor>
#include <QDataStream>
#include <QDrag>
#include <QGuiApplication>
#include <QMimeData>
#include <QPoint>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

namespace
{
bool releaseTab(QQuickItem *view, QObject *model)
{
    QVariant released;
    QMetaObject::invokeMethod(view, "releaseTab", Q_RETURN_ARG(QVariant, released), Q_ARG(QVariant, QVariant::fromValue(model)));
    return released.toBool();
}

void adoptTab(QQuickItem *view, QObject *model, int index)
{
    QVariant ignored;
    QMetaObject::invokeMethod(view, "adoptTab", Q_RETURN_ARG(QVariant, ignored), Q_ARG(QVariant, QVariant::fromValue(model)), Q_ARG(QVariant, index));
}
}

TabDrag *TabDrag::instance()
{
    static TabDrag *drag = new TabDrag;
    return drag;
}

TabDrag *TabDrag::create(QQmlEngine *, QJSEngine *)
{
    auto drag = instance();
    QJSEngine::setObjectOwnership(drag, QJSEngine::CppOwnership);
    return drag;
}

TabDrag::TabDrag(QObject *parent)
    : QObject(parent)
{
}

QString TabDrag::mimeType()
{
    return QStringLiteral("application/x-wildos-files-tab");
}

QQuickWindow *TabDrag::windowWith(QQuickItem *from, QObject *model)
{
    QQuickWindow *source = from->window();
    if (!releaseTab(from, model)) {
        return nullptr;
    }
    // The new window has the size of the one the tab left, restored if
    // that one is maximised, as on Windows.
    QVariantMap properties{{QStringLiteral("startTabs"), QVariantList{QVariant::fromValue(model)}},
                           {QStringLiteral("visibility"), QVariant::fromValue(QWindow::Windowed)}};
    if (source && source->visibility() == QWindow::Windowed) {
        properties.insert(QStringLiteral("width"), source->width());
        properties.insert(QStringLiteral("height"), source->height());
    }
    QQuickWindow *window = App::instance()->createWindow(properties);
    if (!window) {
        adoptTab(from, model, -1);
    }
    return window;
}

void TabDrag::tearOff(QQuickItem *view, QObject *model, const QPointF &grab)
{
    if (!view || !model || active()) {
        return;
    }
    // After the caller returns: letting go of the tab rebuilds the strip
    // the call came from.
    QTimer::singleShot(0, this, [this, view = QPointer(view), model = QPointer(model), grab] {
        if (!view || !model || active()) {
            return;
        }
        if (QQuickWindow *window = windowWith(view, model)) {
            run(window->property("filesView").value<QQuickItem *>(), model, window, grab);
        }
    });
}

void TabDrag::dragWindow(QQuickItem *view, QObject *model, const QPointF &grab)
{
    if (!view || !model || active()) {
        return;
    }
    QTimer::singleShot(0, this, [this, view = QPointer(view), model = QPointer(model), grab] {
        if (view && model && view->window()) {
            run(view, model, view->window(), grab);
        }
    });
}

void TabDrag::moveToNewWindow(QQuickItem *view, QObject *model)
{
    if (!view || !model) {
        return;
    }
    QTimer::singleShot(0, this, [this, view = QPointer(view), model = QPointer(model)] {
        if (view && model) {
            windowWith(view, model);
        }
    });
}

bool TabDrag::accepts(QQuickItem *view) const
{
    return active() && view && view->window() != m_follow;
}

void TabDrag::land(QQuickItem *view, int index)
{
    if (active() && view) {
        m_target = view;
        m_index = index;
    }
}

void TabDrag::adopt(QObject *model, QQuickItem *view)
{
    if (model && view) {
        model->setParent(view);
    }
}

void TabDrag::run(QQuickItem *view, QObject *model, QQuickWindow *window, const QPointF &grab)
{
    if (!view || !model || !window || active()) {
        return;
    }
    m_model = model;
    m_follow = window;
    m_target.clear();
    m_index = -1;
    Q_EMIT activeChanged();

    QPointer<QQuickItem> source(view);
    auto *mime = new QMimeData;
    // Only this process can make sense of the tab, so the drag names it.
    mime->setData(mimeType(), QByteArray::number(QCoreApplication::applicationPid()));
    const bool wayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    if (wayland) {
        // Qt's Wayland plugin hands the window named here to the
        // compositor (xdg-toplevel-drag, as Qt's own floating docks use),
        // which keeps it under the pointer for the whole drag, across
        // other windows, and leaves it where it is dropped.
        QByteArray windowData;
        QDataStream windowStream(&windowData, QIODevice::WriteOnly);
        windowStream << reinterpret_cast<qintptr>(static_cast<QWindow *>(window));
        mime->setData(QStringLiteral("application/x-qt-mainwindowdrag-window"), windowData);
        QByteArray offsetData;
        QDataStream offsetStream(&offsetData, QIODevice::WriteOnly);
        offsetStream << grab.toPoint();
        mime->setData(QStringLiteral("application/x-qt-mainwindowdrag-position"), offsetData);
    }
    auto *drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->exec(Qt::MoveAction);

    QPointer<QObject> moved = m_model;
    QPointer<QQuickItem> target = m_target;
    QPointer<QQuickWindow> follow = m_follow;
    const int index = m_index;
    m_model.clear();
    m_follow.clear();
    m_target.clear();
    m_index = -1;

    if (moved && target && source && target != source) {
        if (releaseTab(source, moved)) {
            adoptTab(target, moved, index);
            if (QQuickWindow *joined = target->window()) {
                joined->requestActivate();
                KWindowSystem::activateWindow(joined);
            }
        }
    } else if (!wayland && follow && !target) {
        // Elsewhere the window only learns where the drag ended.
        follow->setPosition(QCursor::pos() - grab.toPoint());
    }
    Q_EMIT activeChanged();
    Q_EMIT finished();
}
