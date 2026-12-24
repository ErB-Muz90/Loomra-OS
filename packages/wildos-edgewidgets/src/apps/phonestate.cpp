#include "phonestate.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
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

// Kept across restarts; cleared when the phone is unpaired.
QString cacheFolder()
{
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cache.isEmpty()) {
        return QString();
    }
    const QString folder = cache + QStringLiteral("/wildos-edgewidgets");
    QDir().mkpath(folder);
    return folder;
}
}

PhoneState::PhoneState(QObject *parent)
    : QObject(parent)
    , m_directory(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link"))
    , m_stateFile(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-edgewidgets/phone.json"))
{
    // The folder is watched rather than the file: a pairing writes
    // devices.json with a rename.
    QDir().mkpath(m_directory);
    m_watcher.addPath(m_directory);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &PhoneState::readPaired);
    connect(PhoneScreen::instance(), &PhoneScreen::changed, this, &PhoneState::changed);
    connect(PhoneScreen::instance(), &PhoneScreen::seen, this, [this] {
        if (hasNews()) {
            markSeen();
            Q_EMIT changed();
        }
    });
    load();
    readPaired();
}

void PhoneState::readPaired()
{
    QFile file(m_directory + QStringLiteral("/devices.json"));
    QString id;
    QString name;
    if (file.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) {
            const QJsonObject device = value.toObject();
            if (device.value(QStringLiteral("type")).toString() == QLatin1String("phone")) {
                id = device.value(QStringLiteral("id")).toString();
                name = device.value(QStringLiteral("name")).toString();
                break;
            }
        }
    }
    if (id == m_id) {
        return;
    }
    m_id = id;
    m_name = name;
    m_reachable = false;
    m_battery = -1;
    m_charging = false;
    m_signal = -1;
    PhoneScreen::instance()->restore(m_id);
    Q_EMIT changed();
    if (!m_id.isEmpty()) {
        connectService();
    }
}

void PhoneState::connectService()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_connected) {
        bus.connect(Service, Path, Service, QStringLiteral("DeviceChanged"), this, SLOT(onDeviceChanged(QString, QVariantMap)));
        bus.connect(Service, Path, Service, QStringLiteral("DeviceRemoved"), this, SLOT(onDeviceRemoved(QString)));
        bus.connect(Service, Path, Service, QStringLiteral("PacketReceived"), this, SLOT(onPacket(QString, QString, QString, qint64, bool)));
        m_connected = true;
    }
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

void PhoneState::apply(const QVariantMap &device)
{
    if (device.value(QStringLiteral("id")).toString() != m_id) {
        return;
    }
    const bool wasReachable = m_reachable;
    m_name = device.value(QStringLiteral("name")).toString();
    m_reachable = device.value(QStringLiteral("reachable")).toBool();
    m_battery = m_reachable ? device.value(QStringLiteral("battery"), -1).toInt() : -1;
    m_charging = device.value(QStringLiteral("charging")).toBool();
    m_signal = m_reachable ? device.value(QStringLiteral("signal"), -1).toInt() : -1;
    Q_EMIT changed();
    if (m_reachable && !wasReachable) {
        requestScreen();
    }
}

void PhoneState::onDeviceChanged(const QString &id, const QVariantMap &device)
{
    if (id == m_id) {
        apply(device);
    }
}

void PhoneState::onDeviceRemoved(const QString &id)
{
    if (id == m_id) {
        readPaired();
    }
}

void PhoneState::onPacket(const QString &type, const QString &id, const QString &body, qint64 packetId, bool hasPayload)
{
    if (id != m_id) {
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(body.toUtf8()).object();
    bool updated = false;
    if (type == QLatin1String("wildos.screen")) {
        PhoneScreen::instance()->receive(id, packetId, hasPayload, object.value(QStringLiteral("unavailable")).toBool());
        return;
    }
    if (type == QLatin1String("kdeconnect.sms.messages")) {
        for (const QJsonValue &value : object.value(QStringLiteral("messages")).toArray()) {
            const QJsonObject message = value.toObject();
            // Type 1 is a text that came in.
            const qint64 date = message.value(QStringLiteral("date")).toInteger();
            if (message.value(QStringLiteral("type")).toInt(1) != 1 || date <= m_messageDate) {
                continue;
            }
            const QJsonObject from = message.value(QStringLiteral("addresses")).toArray().first().toObject();
            const QString name = from.value(QStringLiteral("name")).toString().left(64);
            m_messageFrom = name.isEmpty() ? from.value(QStringLiteral("address")).toString().left(64) : name;
            m_messageText = message.value(QStringLiteral("sensitive")).toBool()
                ? tr("Verification code")
                : message.value(QStringLiteral("body")).toString().simplified().left(200);
            m_messageDate = date;
            updated = true;
        }
    } else if (type == QLatin1String("kdeconnect.telephony") && object.value(QStringLiteral("event")).toString() == QLatin1String("missedCall")) {
        const QString name = object.value(QStringLiteral("contactName")).toString().left(64);
        m_callFrom = name.isEmpty() ? object.value(QStringLiteral("phoneNumber")).toString().left(64) : name;
        m_callWhen = QDateTime::currentDateTime();
        updated = true;
    }
    if (updated) {
        save();
        Q_EMIT changed();
    }
}

void PhoneState::open()
{
    if (hasNews()) {
        markSeen();
        save();
        Q_EMIT changed();
        Q_EMIT PhoneScreen::instance()->seen();
    }
    QProcess::startDetached(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), QStringLiteral("phone")});
}

void PhoneState::load()
{
    QFile file(m_stateFile);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    m_messageFrom = object.value(QStringLiteral("messageFrom")).toString();
    m_messageText = object.value(QStringLiteral("messageText")).toString();
    m_messageDate = object.value(QStringLiteral("messageDate")).toInteger();
    m_callFrom = object.value(QStringLiteral("callFrom")).toString();
    const qint64 when = object.value(QStringLiteral("callWhen")).toInteger();
    m_callWhen = when ? QDateTime::fromMSecsSinceEpoch(when) : QDateTime();
    m_seenMessage = object.value(QStringLiteral("seenMessage")).toInteger();
    m_seenCall = object.value(QStringLiteral("seenCall")).toInteger();
}

void PhoneState::save() const
{
    QDir().mkpath(QFileInfo(m_stateFile).path());
    QSaveFile file(m_stateFile);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    const QJsonObject object{{QStringLiteral("messageFrom"), m_messageFrom},
                             {QStringLiteral("messageText"), m_messageText},
                             {QStringLiteral("messageDate"), m_messageDate},
                             {QStringLiteral("callFrom"), m_callFrom},
                             {QStringLiteral("callWhen"), m_callWhen.isValid() ? m_callWhen.toMSecsSinceEpoch() : 0},
                             {QStringLiteral("seenMessage"), m_seenMessage},
                             {QStringLiteral("seenCall"), m_seenCall}};
    file.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.commit();
}

bool PhoneState::messageNew() const
{
    const qint64 dayAgo = QDateTime::currentMSecsSinceEpoch() - 24 * 60 * 60 * 1000;
    return !m_messageFrom.isEmpty() && m_messageDate > dayAgo && m_messageDate > m_seenMessage;
}

bool PhoneState::callNew() const
{
    if (m_callFrom.isEmpty() || !m_callWhen.isValid()) {
        return false;
    }
    const qint64 when = m_callWhen.toMSecsSinceEpoch();
    return when > QDateTime::currentMSecsSinceEpoch() - 24 * 60 * 60 * 1000 && when > m_seenCall;
}

void PhoneState::markSeen()
{
    m_seenMessage = m_messageDate;
    m_seenCall = m_callWhen.isValid() ? m_callWhen.toMSecsSinceEpoch() : 0;
}

void PhoneState::setWatching(bool watching)
{
    if (watching == m_watching) {
        return;
    }
    m_watching = watching;
    if (m_watching) {
        requestScreen();
    }
    Q_EMIT changed();
}

void PhoneState::requestScreen()
{
    if (!m_id.isEmpty() && m_reachable && m_watching) {
        PhoneScreen::instance()->request(m_id);
    }
}

PhoneScreen *PhoneScreen::instance()
{
    static PhoneScreen *screen = new PhoneScreen;
    return screen;
}

void PhoneScreen::request(const QString &deviceId)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastRequest < 20 * 1000) {
        return;
    }
    m_lastRequest = now;
    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Send"));
    call << deviceId << QStringLiteral("wildos.screen.request") << QStringLiteral("{}");
    // A phone that does not offer pictures (an older Loomra OS Mobile, or its
    // switch is off) answers FeatureOff; the frame keeps the accent.
    QDBusConnection::sessionBus().asyncCall(call);
}

void PhoneScreen::receive(const QString &deviceId, qint64 packetId, bool hasPayload, bool unavailable)
{
    // Every PhoneState hears the same packet.
    if (packetId == m_lastPacket) {
        return;
    }
    m_lastPacket = packetId;
    // "Unavailable" only means the phone has no picture yet: keep ours.
    if (!hasPayload || unavailable) {
        return;
    }
    fetch(deviceId, packetId);
}

void PhoneScreen::fetch(const QString &deviceId, qint64 packetId)
{
    if (m_fetching) {
        return;
    }
    const QString folder = cacheFolder();
    if (folder.isEmpty()) {
        return;
    }
    QDir().mkpath(folder);
    auto *part = new QFile(folder + QStringLiteral("/phone-screen.part"), this);
    if (!part->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete part;
        return;
    }
    part->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m_fetching = true;
    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("FetchPayload"));
    call << deviceId << packetId << QVariant::fromValue(QDBusUnixFileDescriptor(part->handle()));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 30 * 1000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, part, folder, deviceId](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_fetching = false;
        part->close();
        const bool ok = w->reply().type() == QDBusMessage::ReplyMessage;
        // A JPEG starts FF D8 and is small: a home screen picture 270 wide
        // is a few tens of kilobytes.
        QByteArray head;
        if (ok && part->open(QIODevice::ReadOnly)) {
            head = part->read(2);
            part->close();
        }
        if (!ok || head != QByteArray("\xff\xd8", 2) || part->size() > 2 * 1024 * 1024) {
            part->remove();
            part->deleteLater();
            return;
        }
        // A new name each time, so the picture on screen is never the file
        // being replaced; the one before is removed once this one is in.
        const QString previous = m_url.isLocalFile() ? m_url.toLocalFile() : QString();
        const QString next = folder + QStringLiteral("/phone-screen-%1.jpg").arg(++m_count % 2);
        QFile::remove(next);
        if (!part->rename(next)) {
            part->remove();
            part->deleteLater();
            return;
        }
        part->deleteLater();
        m_url = QUrl::fromLocalFile(next);
        m_deviceId = deviceId;
        if (!previous.isEmpty() && previous != next) {
            QFile::remove(previous);
        }
        QFile owner(folder + QStringLiteral("/phone-screen.id"));
        if (owner.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            owner.write(deviceId.toUtf8() + '\n' + next.section(QLatin1Char('/'), -1).toUtf8());
        }
        Q_EMIT changed();
    });
}

void PhoneScreen::restore(const QString &deviceId)
{
    if (deviceId == m_deviceId && !m_url.isEmpty()) {
        return;
    }
    m_url.clear();
    m_deviceId.clear();
    const QString folder = cacheFolder();
    QFile owner(folder + QStringLiteral("/phone-screen.id"));
    if (folder.isEmpty() || !owner.open(QIODevice::ReadOnly)) {
        Q_EMIT changed();
        return;
    }
    const QList<QByteArray> lines = owner.readAll().split('\n');
    owner.close();
    const QString file = lines.size() > 1 ? folder + QLatin1Char('/') + QString::fromUtf8(lines.at(1)) : QString();
    if (!deviceId.isEmpty() && lines.size() > 1 && QString::fromUtf8(lines.at(0)) == deviceId && QFile::exists(file)) {
        m_url = QUrl::fromLocalFile(file);
        m_deviceId = deviceId;
    } else {
        // Another phone's picture, or the phone was unpaired.
        if (!file.isEmpty()) {
            QFile::remove(file);
        }
        owner.remove();
    }
    Q_EMIT changed();
}
