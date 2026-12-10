#include "linkedphone.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace
{
const QString Service = QStringLiteral("org.wildos.Link");
const QString Path = QStringLiteral("/org/wildos/Link");

QVariantMap unwrap(const QVariant &value)
{
    if (value.canConvert<QDBusArgument>()) {
        QVariantMap map;
        value.value<QDBusArgument>() >> map;
        return map;
    }
    return value.toMap();
}
}

LinkedPhone::LinkedPhone(QObject *parent)
    : QObject(parent)
    , m_directory(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link"))
    , m_watcher(new QFileSystemWatcher(this))
{
    // The folder is watched while there is no file yet, the files once
    // they exist (a pairing writes devices.json with a rename).
    QDir().mkpath(m_directory);
    m_watcher->addPath(m_directory);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        readPaired();
        refreshRecent();
    });
    readPaired();
    refreshRecent();
}

void LinkedPhone::readPaired()
{
    QFile file(m_directory + QStringLiteral("/devices.json"));
    QString id;
    QString name;
    bool linked = false;
    if (file.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) {
            const QJsonObject device = value.toObject();
            linked = true;
            if (device.value(QStringLiteral("type")).toString() == QLatin1String("phone")) {
                id = device.value(QStringLiteral("id")).toString();
                name = device.value(QStringLiteral("name")).toString();
                break;
            }
        }
    }
    // Only another PC linked: the taskbar shows no phone, but the link
    // still starts with the session so that PC can reach this one.
    if (linked && id.isEmpty() && !m_started) {
        m_started = true;
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("StartServiceByName")) << Service << 0u);
    }
    if (id == m_id) {
        return;
    }
    m_id = id;
    m_name = name;
    m_reachable = false;
    m_battery = -1;
    m_charging = false;
    m_canRing = false;
    m_canHotspot = false;
    Q_EMIT changed();
    if (!m_id.isEmpty()) {
        connectService();
    }
}

void LinkedPhone::connectService()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_connected) {
        bus.connect(Service, Path, Service, QStringLiteral("DeviceChanged"), this, SLOT(onDeviceChanged(QString, QVariantMap)));
        bus.connect(Service, Path, Service, QStringLiteral("DeviceRemoved"), this, SLOT(onDeviceRemoved(QString)));
        m_connected = true;
    }
    // This call starts the service if it is not running yet: a paired
    // phone should be able to reach the computer from sign-in on.
    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Device"));
    call << m_id;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            apply(unwrap(reply.arguments().first()));
        }
    });
}

void LinkedPhone::apply(const QVariantMap &device)
{
    if (device.value(QStringLiteral("id")).toString() != m_id) {
        return;
    }
    m_name = device.value(QStringLiteral("name")).toString();
    m_reachable = device.value(QStringLiteral("reachable")).toBool();
    m_battery = m_reachable ? device.value(QStringLiteral("battery"), -1).toInt() : -1;
    m_charging = device.value(QStringLiteral("charging")).toBool();
    const QStringList features = device.value(QStringLiteral("features")).toStringList();
    m_canRing = m_reachable && features.contains(QStringLiteral("findmyphone"));
    m_canHotspot = m_reachable && features.contains(QStringLiteral("hotspot"));
    Q_EMIT changed();
}

void LinkedPhone::onDeviceChanged(const QString &id, const QVariantMap &device)
{
    if (id == m_id) {
        QVariantMap clean = device;
        clean.insert(QStringLiteral("enabled"), unwrap(device.value(QStringLiteral("enabled"))));
        apply(clean);
    }
}

void LinkedPhone::onDeviceRemoved(const QString &id)
{
    if (id == m_id) {
        readPaired();
    }
}

void LinkedPhone::ring()
{
    if (!m_canRing) {
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Send"));
    call << m_id << QStringLiteral("kdeconnect.findmyphone.request") << QStringLiteral("{}");
    QDBusConnection::sessionBus().asyncCall(call);
}

void LinkedPhone::hotspot()
{
    if (!m_canHotspot) {
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Send"));
    call << m_id << QStringLiteral("wildos.hotspot.request") << QStringLiteral("{\"enable\": true}");
    QDBusConnection::sessionBus().asyncCall(call);
}

void LinkedPhone::refreshRecent()
{
    QFile file(m_directory + QStringLiteral("/received.json"));
    QVariantList recent;
    if (file.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) {
            const QJsonObject item = value.toObject();
            const QString path = item.value(QStringLiteral("path")).toString();
            if (QFile::exists(path) && recent.size() < 3) {
                recent.append(QVariantMap{{QStringLiteral("name"), item.value(QStringLiteral("name")).toString()},
                                          {QStringLiteral("path"), path},
                                          {QStringLiteral("when"), item.value(QStringLiteral("when")).toInteger()}});
            }
        }
    }
    if (recent != m_recent) {
        m_recent = recent;
        Q_EMIT recentChanged();
    }
}
