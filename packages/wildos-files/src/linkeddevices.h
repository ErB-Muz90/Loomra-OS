#pragma once

#include <QDBusMessage>
#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

class QTimer;

// Files' side of Linked devices (wildos-link, org.wildos.Link): the linked
// phones and PCs for Send to, and the PCs nearby that are not linked, for
// Send to > PC nearby. Linked devices come from the link's own list, so
// opening a menu never starts the link; whether each is connected is asked
// only when the link is already running. Looking for nearby PCs starts it,
// and happens only while the dialog for it is open.
class LinkedDevices : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Unlinked Loomra OS PCs that answered, while looking: id, name, address.
    Q_PROPERTY(QVariantList nearby READ nearby NOTIFY nearbyChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY lookingChanged)

public:
    explicit LinkedDevices(QObject *parent = nullptr);

    static bool installed();
    // Send to entries: kind "linked", text, icon, target (wildos-link:<id>)
    // and enabled, greyed with "(not connected)" when it is not.
    static QVariantList sendTargets();
    // Sends each file; returns how many went.
    static int send(const QString &deviceId, const QList<QUrl> &urls);

    QVariantList nearby() const { return m_nearby; }
    bool looking() const { return m_looking; }

    Q_INVOKABLE void startLooking();
    Q_INVOKABLE void stopLooking();
    // Offers each file to a nearby PC, which asks its person first; the link
    // shows how each went in notifications.
    Q_INVOKABLE bool offer(const QString &id, const QList<QUrl> &urls);

Q_SIGNALS:
    void nearbyChanged();
    void lookingChanged();

private Q_SLOTS:
    void onNearbyChanged(const QDBusMessage &message);

private:
    void ask();

    QVariantList m_nearby;
    bool m_looking = false;
    bool m_connected = false;
    QTimer *m_renew;
};
