#pragma once

#include <QDBusContext>
#include <QObject>
#include <QVariantMap>

class Service;

// This PC's own notifications shown on a linked PC, for each one whose
// Notifications switch is on here (off until chosen). Plasma's
// notification server tells registered watchers about every notification
// (org.kde.NotificationManager.RegisterWatcher, as KDE Connect uses), so
// this registers only while at least one linked PC wants them. They go as
// kdeconnect.notification, title and text only, and their removal follows.
// Low-urgency and transient ones stay here, and so do the ones this daemon
// shows itself (hint x-wildos-link), so two PCs never echo each other.
class Forward : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.NotificationWatcher")

public:
    explicit Forward(Service *service);

public Q_SLOTS:
    void Notify(uint id, const QString &appName, uint replacesId, const QString &appIcon, const QString &summary, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int timeout);
    void CloseNotification(uint id);

private:
    void update();
    QStringList targets() const;
    bool fromServer() const;
    void sendAll(const QJsonObject &body);

    Service *m_service;
    bool m_registered = false;
    bool m_exported = false;
};
