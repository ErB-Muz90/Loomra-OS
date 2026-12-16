#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QQuickWindow>

// Put inside a panel widget's pop-up to keep Plasma from offering to resize
// it. Plasma's pop-up window (libplasma's AppletPopup) shows a resize
// pointer on every edge away from the taskbar and starts a resize when one
// is pressed, whatever the pop-up's smallest and largest size, so a pop-up
// of one fixed size, as Windows 11's Start and flyouts are, showed a
// pointer that promised a resize it would not take.
//
//     StartMenu { UI.NoPopupResize {} }
//
// It takes the pop-up's resize handler off the window it sits in, and again
// whenever it is moved to another window.
class NoPopupResize : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_ELEMENT

public:
    explicit NoPopupResize(QObject *parent = nullptr);

    void classBegin() override { }
    void componentComplete() override;

private:
    void apply(QQuickWindow *window);

    QPointer<QQuickItem> m_item;
};
