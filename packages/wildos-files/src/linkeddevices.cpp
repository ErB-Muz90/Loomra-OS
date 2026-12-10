#include "linkeddevices.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>

namespace
{
const QString Service = QStringLiteral("org.wildos.Link");
const QString Path = QStringLiteral("/org/wildos/Link");
// FindNearby looks for at most two minutes; the dialog asks again before
// that runs out, for as long as it is open.
constexpr uint LookSeconds = 60;

QVariantList readDevices(const QVariant &value)
{
    QVariantList list;
    const QDBusArgument arg = value.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        QVariantMap device;
        arg >> device;
        list.append(device);
    }
    arg.endArray();
    return list;
}

QDBusMessage call(const QString &method, const QVariantList &args)
{
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, method);
    message.setArguments(args);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 3000);
}
}

LinkedDevices::LinkedDevices(QObject *parent)
    : QObject(parent)
    , m_renew(new QTimer(this))
{
    m_renew->setInterval(int(LookSeconds - 10) * 1000);
    connect(m_renew, &QTimer::timeout, this, &LinkedDevices::ask);
}

bool LinkedDevices::installed()
{
    return QFile::exists(QStringLiteral("/usr/libexec/wildos/wildos-link"));
}

QVariantList LinkedDevices::sendTargets()
{
    QVariantList list;
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link/devices.json"));
    if (!installed() || !file.open(QIODevice::ReadOnly)) {
        return list;
    }
    const QJsonArray devices = QJsonDocument::fromJson(file.readAll()).array();
    if (devices.isEmpty()) {
        return list;
    }
    // Who can take a file right now, only if the link is already running.
    QStringList ready;
    auto *bus = QDBusConnection::sessionBus().interface();
    if (bus && bus->isServiceRegistered(Service)) {
        const QDBusMessage reply = call(QStringLiteral("Devices"), {});
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            for (const QVariant &value : readDevices(reply.arguments().first())) {
                const QVariantMap device = value.toMap();
                if (device.value(QStringLiteral("features")).toStringList().contains(QStringLiteral("share"))) {
                    ready.append(device.value(QStringLiteral("id")).toString());
                }
            }
        }
    }
    for (const QJsonValue &value : devices) {
        const QJsonObject device = value.toObject();
        const QString id = device.value(QStringLiteral("id")).toString();
        const QString type = device.value(QStringLiteral("type")).toString();
        QString name = device.value(QStringLiteral("name")).toString();
        if (name.isEmpty()) {
            name = type == QLatin1String("phone") ? QCoreApplication::translate("LinkedDevices", "Phone") : QCoreApplication::translate("LinkedDevices", "PC");
        }
        const bool on = ready.contains(id);
        const QString icon = type == QLatin1String("phone") ? QStringLiteral("phone")
            : device.value(QStringLiteral("formFactor")).toString() == QLatin1String("laptop") ? QStringLiteral("laptop")
                                                                                               : QStringLiteral("desktop");
        list.append(QVariantMap{
            {QStringLiteral("kind"), QStringLiteral("linked")},
            {QStringLiteral("text"), on ? name : QCoreApplication::translate("LinkedDevices", "%1 (not connected)").arg(name)},
            {QStringLiteral("icon"), icon},
            {QStringLiteral("target"), QUrl(QStringLiteral("wildos-link:") + id)},
            {QStringLiteral("enabled"), on},
        });
    }
    return list;
}

int LinkedDevices::send(const QString &deviceId, const QList<QUrl> &urls)
{
    int sent = 0;
    for (const QUrl &url : urls) {
        QFile file(url.toLocalFile());
        if (!url.isLocalFile() || !QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QString body = QString::fromUtf8(
            QJsonDocument(QJsonObject{{QStringLiteral("filename"), QFileInfo(file).fileName()}}).toJson(QJsonDocument::Compact));
        // The link takes its own copy of the descriptor before it answers.
        const QDBusMessage reply = call(QStringLiteral("SendPayload"), {deviceId, QStringLiteral("kdeconnect.share.request"), body,
                                                                        QVariant::fromValue(QDBusUnixFileDescriptor(file.handle())), qint64(file.size())});
        if (reply.type() == QDBusMessage::ReplyMessage) {
            ++sent;
        }
    }
    return sent;
}

void LinkedDevices::startLooking()
{
    if (!installed()) {
        return;
    }
    if (!m_connected) {
        QDBusConnection::sessionBus().connect(Service, Path, Service, QStringLiteral("NearbyChanged"), this,
                                              SLOT(onNearbyChanged(QDBusMessage)));
        m_connected = true;
    }
    m_looking = true;
    Q_EMIT lookingChanged();
    m_renew->start();
    ask();
}

void LinkedDevices::ask()
{
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("FindNearby"));
    message << LookSeconds;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

void LinkedDevices::stopLooking()
{
    if (!m_looking) {
        return;
    }
    m_renew->stop();
    m_looking = false;
    Q_EMIT lookingChanged();
    QDBusMessage message = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("FindNearby"));
    message << 0u;
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
    m_nearby.clear();
    Q_EMIT nearbyChanged();
}

void LinkedDevices::onNearbyChanged(const QDBusMessage &message)
{
    if (!m_looking || message.arguments().isEmpty()) {
        return;
    }
    QVariantList list;
    // Linked PCs are in Send to already, by name.
    for (const QVariant &value : readDevices(message.arguments().first())) {
        const QVariantMap device = value.toMap();
        if (!device.value(QStringLiteral("linked")).toBool()) {
            list.append(device);
        }
    }
    m_nearby = list;
    Q_EMIT nearbyChanged();
}

bool LinkedDevices::offer(const QString &id, const QList<QUrl> &urls)
{
    int offered = 0;
    for (const QUrl &url : urls) {
        QFile file(url.toLocalFile());
        if (!url.isLocalFile() || !QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QDBusMessage reply = call(QStringLiteral("OfferFile"), {id, QVariant::fromValue(QDBusUnixFileDescriptor(file.handle())),
                                                                      qint64(file.size()), QFileInfo(file).fileName()});
        if (reply.type() == QDBusMessage::ReplyMessage) {
            ++offered;
        }
    }
    return offered > 0;
}
