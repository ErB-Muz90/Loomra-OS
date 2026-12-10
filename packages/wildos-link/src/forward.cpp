#include "forward.h"

#include "packet.h"
#include "service.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QJsonObject>
#include <QRegularExpression>

namespace
{
const QString Server = QStringLiteral("org.freedesktop.Notifications");
const QString ServerPath = QStringLiteral("/org/freedesktop/Notifications");
const QString Manager = QStringLiteral("org.kde.NotificationManager");

// Notification bodies may carry a little markup; the other PC shows text.
QString plain(QString text)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    text.remove(tags);
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\"")).replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    return text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
}
}

Forward::Forward(Service *service)
    : QObject(service)
    , m_service(service)
{
    connect(service, &Service::DeviceChanged, this, &Forward::update);
    connect(service, &Service::DeviceRemoved, this, &Forward::update);
    update();
}

QStringList Forward::targets() const
{
    QStringList ids;
    for (const DeviceRecord &record : m_service->store()->devices()) {
        if (record.type == QLatin1String("desktop") && record.enabled.value(QStringLiteral("notifications"))) {
            ids.append(record.id);
        }
    }
    return ids;
}

void Forward::update()
{
    const bool wanted = !targets().isEmpty();
    if (wanted == m_registered) {
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (wanted && !m_exported) {
        m_exported = bus.registerObject(QStringLiteral("/NotificationWatcher"), this, QDBusConnection::ExportAllSlots);
    }
    bus.call(QDBusMessage::createMethodCall(Server, ServerPath, Manager, wanted ? QStringLiteral("RegisterWatcher") : QStringLiteral("UnRegisterWatcher")),
             QDBus::NoBlock);
    m_registered = wanted;
}

// Only the notification server's word counts, not any program that calls
// this object.
bool Forward::fromServer() const
{
    if (!calledFromDBus()) {
        return false;
    }
    const QDBusReply<QString> owner = connection().interface()->serviceOwner(Server);
    return owner.isValid() && owner.value() == message().service();
}

void Forward::sendAll(const QJsonObject &body)
{
    for (const QString &id : targets()) {
        m_service->sendPacket(id, Packet::make(QStringLiteral("kdeconnect.notification"), body));
    }
}

void Forward::Notify(uint id, const QString &appName, uint replacesId, const QString &, const QString &summary, const QString &body,
                     const QStringList &, const QVariantMap &hints, int)
{
    if (!fromServer() || hints.value(QStringLiteral("x-wildos-link")).toBool() || hints.value(QStringLiteral("transient")).toBool()
        || hints.value(QStringLiteral("urgency"), 1).toInt() == 0 || (summary.isEmpty() && body.isEmpty())) {
        return;
    }
    sendAll({
        {QStringLiteral("id"), QStringLiteral("pc-%1").arg(replacesId ? replacesId : id)},
        {QStringLiteral("appName"), appName.left(64)},
        {QStringLiteral("title"), plain(summary).left(200)},
        {QStringLiteral("text"), plain(body).left(2000)},
        {QStringLiteral("isClearable"), true},
    });
}

void Forward::CloseNotification(uint id)
{
    if (!fromServer()) {
        return;
    }
    sendAll({{QStringLiteral("id"), QStringLiteral("pc-%1").arg(id)}, {QStringLiteral("isCancel"), true}});
}
