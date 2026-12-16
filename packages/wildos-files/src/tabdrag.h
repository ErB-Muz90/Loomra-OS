#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

// Moves tabs between Files windows, as File Explorer does: a tab dragged
// out of its strip becomes a window of its own that follows the pointer,
// and a tab or one-tab window dropped on another window's tabs joins them.
// Every window lives in this one process, so a tab moves as its
// FolderModel, keeping its history, selection and view; the drag only
// says that a tab is on the move, and which one is kept here.
class TabDrag : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString mimeType READ mimeType CONSTANT)

public:
    static TabDrag *instance();
    static TabDrag *create(QQmlEngine *, QJSEngine *);

    bool active() const { return !m_model.isNull(); }
    static QString mimeType();

    // `grab` is where the pointer holds the window, in its coordinates.
    Q_INVOKABLE void tearOff(QQuickItem *view, QObject *model, const QPointF &grab);
    // A window with one tab: the tab drags the whole window.
    Q_INVOKABLE void dragWindow(QQuickItem *view, QObject *model, const QPointF &grab);
    Q_INVOKABLE void moveToNewWindow(QQuickItem *view, QObject *model);
    // Whether the tab being dragged may join this window's tabs.
    Q_INVOKABLE bool accepts(QQuickItem *view) const;
    // Called by the tab strip it was dropped on, with the place it goes.
    Q_INVOKABLE void land(QQuickItem *view, int index);
    // Gives a tab's model to the view that now shows it, so it outlives
    // the window it came from.
    Q_INVOKABLE void adopt(QObject *model, QQuickItem *view);

Q_SIGNALS:
    void activeChanged();
    void finished();

private:
    explicit TabDrag(QObject *parent = nullptr);
    QQuickWindow *windowWith(QQuickItem *from, QObject *model);
    void run(QQuickItem *view, QObject *model, QQuickWindow *window, const QPointF &grab);

    QPointer<QObject> m_model;
    QPointer<QQuickWindow> m_follow;
    QPointer<QQuickItem> m_target;
    int m_index = -1;
};
