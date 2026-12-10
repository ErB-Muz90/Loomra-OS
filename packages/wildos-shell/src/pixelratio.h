#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

// How many real pixels one of an item's pixels covers, for sizing images to
// the screen. QML's Screen.devicePixelRatio is the screen's whole-number
// Wayland scale, 3 at 225%, so a wallpaper sized with it loads 1.8 times
// the pixels the screen has and holds them twice, in memory and on the
// graphics card. The window's own ratio is the real one, 2.25.
class PixelRatio : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *item READ item WRITE setItem NOTIFY itemChanged)
    // 0 until the item is in a window.
    Q_PROPERTY(qreal ratio READ ratio NOTIFY ratioChanged)

public:
    using QObject::QObject;

    QQuickItem *item() const { return m_item; }
    void setItem(QQuickItem *item);
    qreal ratio() const { return m_ratio; }

Q_SIGNALS:
    void itemChanged();
    void ratioChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void watchWindow(QQuickWindow *window);
    void update();

    QPointer<QQuickItem> m_item;
    QPointer<QQuickWindow> m_window;
    qreal m_ratio = 0;
};
