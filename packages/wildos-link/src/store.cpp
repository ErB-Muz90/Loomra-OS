#include "store.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <qt6keychain/keychain.h>

namespace
{
const QString Service = QStringLiteral("wildos-link");
const QString IdentityKey = QStringLiteral("identity");

QString secretName(const QString &deviceId)
{
    return QStringLiteral("pair-") + deviceId;
}
}

Store::Store(const QString &directory, bool useKeychain, QObject *parent)
    : QObject(parent)
    , m_directory(directory)
    , m_useKeychain(useKeychain)
{
}

const QStringList &Store::features()
{
    static const QStringList all = {
        QStringLiteral("notifications"), QStringLiteral("sms"),      QStringLiteral("telephony"), QStringLiteral("clipboard"),
        QStringLiteral("share"),         QStringLiteral("hotspot"),  QStringLiteral("camera"),    QStringLiteral("findmyphone"),
        QStringLiteral("mpris"),         QStringLiteral("battery"),  QStringLiteral("approve"),   QStringLiteral("lock"),
        QStringLiteral("presence"),      QStringLiteral("live"),     QStringLiteral("handoff"),   QStringLiteral("appstream"),
        QStringLiteral("sync"),          QStringLiteral("backup"),   QStringLiteral("manage"),    QStringLiteral("automations"),
        QStringLiteral("screen"),
    };
    return all;
}

bool Store::defaultEnabled(const QString &feature, const QString &peerType)
{
    if (peerType == QLatin1String("desktop")) {
        static const QStringList shared = {QStringLiteral("clipboard"), QStringLiteral("share"), QStringLiteral("presence"),
                                           QStringLiteral("sync")};
        return shared.contains(feature);
    }
    return feature != QLatin1String("camera");
}

bool Store::load()
{
    QDir().mkpath(m_directory);
    QFile::setPermissions(m_directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    // Keys used to be kept in the wallet, which asks for its password after
    // a fingerprint sign-in. They are 0600 files in the private directory
    // now. The wallet is read only to move a paired PC's keys over, never
    // on a PC with nothing paired.
    if (m_useKeychain) {
        const QJsonArray paired = [this] {
            QFile list(m_directory + QStringLiteral("/devices.json"));
            return list.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(list.readAll()).array() : QJsonArray();
        }();
        m_useKeychain = !paired.isEmpty();
    }

    const QByteArray pem = readSecret(IdentityKey);
    if (!pem.isEmpty()) {
        m_identity = Crypto::fromPrivatePem(pem);
    }
    if (!m_identity) {
        m_identity = Crypto::generateEd25519();
        if (!m_identity || !writeSecret(IdentityKey, Crypto::privatePem(m_identity.get()))) {
            qWarning("wildos-link: could not make or keep an identity key");
            return false;
        }
    }

    QFile file(m_directory + QStringLiteral("/devices.json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray list = QJsonDocument::fromJson(file.readAll()).array();
        for (const QJsonValue &value : list) {
            const QJsonObject object = value.toObject();
            DeviceRecord record;
            record.identityKey = QByteArray::fromBase64(object.value(QStringLiteral("identityKey")).toString().toLatin1());
            record.id = Crypto::deviceId(record.identityKey);
            if (record.identityKey.size() != 32 || record.id != object.value(QStringLiteral("id")).toString()) {
                continue;
            }
            record.name = object.value(QStringLiteral("name")).toString();
            record.type = object.value(QStringLiteral("type")).toString();
            record.address = object.value(QStringLiteral("address")).toString();
            record.lastSeen = object.value(QStringLiteral("lastSeen")).toInteger();
            record.formFactor = object.value(QStringLiteral("formFactor")).toString();
            const QJsonObject enabled = object.value(QStringLiteral("enabled")).toObject();
            for (const QString &feature : features()) {
                record.enabled.insert(feature, enabled.contains(feature) ? enabled.value(feature).toBool() : defaultEnabled(feature, record.type));
            }
            record.pairSecret = QByteArray::fromBase64(readSecret(secretName(record.id)));
            if (record.pairSecret.size() != 32) {
                qWarning("wildos-link: the pair secret for %s is missing; it has to be paired again", qPrintable(record.id));
                continue;
            }
            m_devices.insert(record.id, record);
        }
    }
    return true;
}

QByteArray Store::identityPublic() const
{
    return Crypto::publicRaw(m_identity.get());
}

QString Store::deviceId() const
{
    return Crypto::deviceId(identityPublic());
}

const DeviceRecord *Store::device(const QString &id) const
{
    const auto it = m_devices.constFind(id);
    return it == m_devices.cend() ? nullptr : &it.value();
}

const DeviceRecord *Store::deviceByKey(const QByteArray &identityKey) const
{
    return identityKey.size() == 32 ? device(Crypto::deviceId(identityKey)) : nullptr;
}

void Store::add(const DeviceRecord &record)
{
    DeviceRecord copy = record;
    for (const QString &feature : features()) {
        if (!copy.enabled.contains(feature)) {
            copy.enabled.insert(feature, defaultEnabled(feature, copy.type));
        }
    }
    writeSecret(secretName(copy.id), copy.pairSecret.toBase64());
    m_devices.insert(copy.id, copy);
    saveDevices();
}

void Store::remove(const QString &id)
{
    if (m_devices.remove(id) > 0) {
        deleteSecret(secretName(id));
        saveDevices();
    }
}

void Store::setEnabled(const QString &id, const QString &feature, bool on)
{
    auto it = m_devices.find(id);
    if (it != m_devices.end() && features().contains(feature)) {
        it->enabled.insert(feature, on);
        saveDevices();
    }
}

void Store::setAddress(const QString &id, const QString &address)
{
    auto it = m_devices.find(id);
    if (it != m_devices.end() && it->address != address) {
        it->address = address;
        saveDevices();
    }
}

void Store::setFormFactor(const QString &id, const QString &formFactor)
{
    auto it = m_devices.find(id);
    if (it != m_devices.end() && it->formFactor != formFactor) {
        it->formFactor = formFactor;
        saveDevices();
    }
}

void Store::setLastSeen(const QString &id, qint64 when)
{
    auto it = m_devices.find(id);
    if (it != m_devices.end()) {
        // Kept in memory; written with the next real change, not on every packet.
        it->lastSeen = when;
    }
}

void Store::saveDevices() const
{
    QJsonArray list;
    for (const DeviceRecord &record : m_devices) {
        QJsonObject enabled;
        for (auto it = record.enabled.cbegin(); it != record.enabled.cend(); ++it) {
            enabled.insert(it.key(), it.value());
        }
        list.append(QJsonObject{
            {QStringLiteral("id"), record.id},
            {QStringLiteral("name"), record.name},
            {QStringLiteral("type"), record.type},
            {QStringLiteral("identityKey"), QString::fromLatin1(record.identityKey.toBase64())},
            {QStringLiteral("address"), record.address},
            {QStringLiteral("lastSeen"), record.lastSeen},
            {QStringLiteral("formFactor"), record.formFactor},
            {QStringLiteral("enabled"), enabled},
        });
    }
    QSaveFile file(m_directory + QStringLiteral("/devices.json"));
    if (file.open(QIODevice::WriteOnly)) {
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        file.write(QJsonDocument(list).toJson());
        file.commit();
    }
}

QByteArray Store::readSecret(const QString &key) const
{
    QFile file(m_directory + QStringLiteral("/secret-") + key);
    if (file.open(QIODevice::ReadOnly)) {
        return file.readAll();
    }
    if (!m_useKeychain) {
        return QByteArray();
    }
    QKeychain::ReadPasswordJob job(Service);
    job.setAutoDelete(false);
    job.setKey(key);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
    if (job.error() != QKeychain::NoError) {
        return QByteArray();
    }
    const QByteArray value = job.binaryData();
    if (writeSecret(key, value)) {
        QKeychain::DeletePasswordJob remove(Service);
        remove.setAutoDelete(false);
        remove.setKey(key);
        QEventLoop removed;
        QObject::connect(&remove, &QKeychain::Job::finished, &removed, &QEventLoop::quit);
        remove.start();
        removed.exec();
    }
    return value;
}

bool Store::writeSecret(const QString &key, const QByteArray &value) const
{
    QSaveFile file(m_directory + QStringLiteral("/secret-") + key);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.write(value);
    return file.commit();
}

void Store::deleteSecret(const QString &key) const
{
    QFile::remove(m_directory + QStringLiteral("/secret-") + key);
}
