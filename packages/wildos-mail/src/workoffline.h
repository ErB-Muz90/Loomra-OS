#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

// Work offline, as Outlook has under Send / Receive: Mail, Calendar, People
// and Tasks make no connections at all until it is turned off again, and
// what is sent waits in the Outbox. Kept across restarts. Calendar, People
// and Tasks sync in evolution-data-server's own services, so it reaches
// those through EDS's network monitor setting, which they all follow live:
// pointed at the always-offline monitor in gio/offlinemonitor.c, every
// calendar and address book in them goes offline at once.
class WorkOffline : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    static WorkOffline *instance();
    static WorkOffline *create(QQmlEngine *, QJSEngine *);

    bool active() const
    {
        return m_active;
    }
    void setActive(bool active);

    // Offline for this run only, the saved choice left as it is: the copy
    // of Mail another program starts after Quit Mail.
    void holdForThisRun();

Q_SIGNALS:
    void activeChanged();

private:
    explicit WorkOffline(QObject *parent = nullptr);
    static void applyToDataServer(bool offline);

    bool m_active = false;
};
