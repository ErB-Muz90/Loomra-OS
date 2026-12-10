#include "notifications.h"

#include "packet.h"
#include "service.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString Server = QStringLiteral("org.freedesktop.Notifications");
const QString ServerPath = QStringLiteral("/org/freedesktop/Notifications");
const QString Reply = QStringLiteral("inline-reply");
// The freedesktop reason for "dismissed by the user".
constexpr uint DismissedByUser = 2;
}

Notifications::Notifications(Service *service)
    : QObject(service)
    , m_service(service)
{
    connect(service, &Service::PacketReceived, this, [this](const QString &type, const QString &id, const QString &body) {
        onPacket(type, id, body);
    });
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(Server, ServerPath, Server, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint, QString)));
    bus.connect(Server, ServerPath, Server, QStringLiteral("NotificationReplied"), this, SLOT(onReplied(uint, QString)));
    bus.connect(Server, ServerPath, Server, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

void Notifications::onPacket(const QString &type, const QString &deviceId, const QString &body)
{
    if (type != QLatin1String("kdeconnect.notification")) {
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(body.toUtf8()).object();
    const QString phoneId = object.value(QStringLiteral("id")).toString();
    if (phoneId.isEmpty()) {
        return;
    }
    if (object.value(QStringLiteral("isCancel")).toBool()) {
        close(deviceId, phoneId);
        return;
    }
    // Silent ones are the phone's ongoing notices (music playing, a
    // download); the flyout shows those, not a popup.
    if (object.value(QStringLiteral("silent")).toBool()) {
        return;
    }
    show(deviceId, object);
}

uint Notifications::localFor(const QString &deviceId, const QString &phoneId) const
{
    for (auto it = m_shown.cbegin(); it != m_shown.cend(); ++it) {
        if (it->deviceId == deviceId && it->phoneId == phoneId) {
            return it.key();
        }
    }
    return 0;
}

void Notifications::show(const QString &deviceId, const QJsonObject &body)
{
    const QString phoneId = body.value(QStringLiteral("id")).toString();
    const QString app = body.value(QStringLiteral("appName")).toString().left(64);
    QString title = body.value(QStringLiteral("title")).toString().left(200);
    QString text = body.value(QStringLiteral("text")).toString().left(2000);
    if (title.isEmpty()) {
        title = app;
    }
    const QString replyId = body.value(QStringLiteral("requestReplyId")).toString();

    QStringList actions;
    for (const QJsonValue &action : body.value(QStringLiteral("actions")).toArray()) {
        const QString name = action.toString().left(40);
        if (!name.isEmpty() && actions.size() < 6) {
            actions << QStringLiteral("phone:") + name << name;
        }
    }
    QVariantMap hints{
        {QStringLiteral("desktop-entry"), QStringLiteral("org.wildos.Settings")},
        {QStringLiteral("x-kde-origin-name"), app},
        // Never sent on to another linked PC (forward.h).
        {QStringLiteral("x-wildos-link"), true},
    };
    if (!replyId.isEmpty()) {
        actions << Reply << tr("Reply");
        hints.insert(QStringLiteral("x-kde-reply-placeholder-text"), tr("Reply on your phone"));
        hints.insert(QStringLiteral("x-kde-reply-submit-button-text"), tr("Send"));
    }

    QDBusInterface server(Server, ServerPath, Server);
    // The same phone notification updated (a chat with a new message)
    // replaces the one already shown.
    const uint previous = localFor(deviceId, phoneId);
    const QDBusReply<uint> reply = server.call(QStringLiteral("Notify"), app, previous, QStringLiteral("phone"), title,
                                               text.toHtmlEscaped(), actions, hints, -1);
    if (!reply.isValid()) {
        return;
    }
    m_shown.insert(reply.value(), {deviceId, phoneId, replyId});
}

void Notifications::close(const QString &deviceId, const QString &phoneId)
{
    const uint local = localFor(deviceId, phoneId);
    if (!local) {
        return;
    }
    m_closingHere.insert(local);
    m_shown.remove(local);
    QDBusInterface(Server, ServerPath, Server).call(QDBus::NoBlock, QStringLiteral("CloseNotification"), local);
}

void Notifications::onActionInvoked(uint id, const QString &key)
{
    const auto it = m_shown.constFind(id);
    if (it == m_shown.cend() || !key.startsWith(QLatin1String("phone:"))) {
        return;
    }
    m_service->sendPacket(it->deviceId, Packet::make(QStringLiteral("kdeconnect.notification.action"),
                                                      {{QStringLiteral("key"), it->phoneId}, {QStringLiteral("action"), key.mid(6)}}));
}

void Notifications::onReplied(uint id, const QString &text)
{
    const auto it = m_shown.constFind(id);
    if (it == m_shown.cend() || it->replyId.isEmpty() || text.isEmpty()) {
        return;
    }
    m_service->sendPacket(it->deviceId, Packet::make(QStringLiteral("kdeconnect.notification.reply"),
                                                      {{QStringLiteral("requestReplyId"), it->replyId}, {QStringLiteral("message"), text.left(2000)}}));
}

void Notifications::onClosed(uint id, uint reason)
{
    if (m_closingHere.remove(id)) {
        return;
    }
    const auto it = m_shown.constFind(id);
    if (it == m_shown.cend()) {
        return;
    }
    const Shown shown = it.value();
    m_shown.remove(id);
    // Only a dismissal clears it on the phone; one that timed out into the
    // history is still unread there.
    if (reason == DismissedByUser) {
        m_service->sendPacket(shown.deviceId, Packet::make(QStringLiteral("kdeconnect.notification.request"),
                                                            {{QStringLiteral("cancel"), shown.phoneId}}));
    }
}
