#include "thunderbolt.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTimer>

namespace
{
const QString service = QStringLiteral("org.freedesktop.bolt");
const QString managerPath = QStringLiteral("/org/freedesktop/bolt");
const QString managerInterface = QStringLiteral("org.freedesktop.bolt1.Manager");
const QString deviceInterface = QStringLiteral("org.freedesktop.bolt1.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

const QString helper = QStringLiteral("/usr/libexec/wildos/settings-thunderbolt");
const QString turnedOnFile = QStringLiteral("/etc/modprobe.d/29-wildos-thunderbolt.conf");

// Intel's Thunderbolt 3 controllers before USB4, which call themselves
// "system peripherals" rather than USB4 hosts: the thunderbolt driver's
// own list (drivers/thunderbolt/nhi.h).
const QList<int> intelControllers = {
    0x1547, 0x156a, 0x156c, 0x1575, 0x1577, 0x15bf, 0x15d2, 0x15d9, 0x15dc, 0x15dd, 0x15de,
    0x15e8, 0x15eb, 0x1134, 0x1137, 0x8a0d, 0x8a17, 0x9a1b, 0x9a1d, 0x9a1f, 0x9a21,
    0x463e, 0x466d, 0xa73e, 0xa76d, 0x7eb2, 0x7ec2, 0x7ec3, 0x5781, 0x5784,
};

QByteArray readSys(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

// Read from PCI, which needs no driver: with the driver kept out, boltd
// has nothing to list.
bool findController()
{
    const QDir pci(QStringLiteral("/sys/bus/pci/devices"));
    for (const QString &name : pci.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString dir = pci.filePath(name) + QLatin1Char('/');
        // PCI class 0c0340: a USB4 host interface, Intel's or AMD's.
        if (readSys(dir + QStringLiteral("class")) == "0x0c0340") {
            return true;
        }
        if (readSys(dir + QStringLiteral("vendor")) == "0x8086"
            && intelControllers.contains(readSys(dir + QStringLiteral("device")).toInt(nullptr, 16))) {
            return true;
        }
    }
    return false;
}

QVariantMap allProperties(const QString &path, const QString &interface)
{
    auto message = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("GetAll"));
    message << interface;
    const QDBusMessage reply = QDBusConnection::systemBus().call(message, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    QVariantMap map;
    const QDBusArgument arg = reply.arguments().constFirst().value<QDBusArgument>();
    arg >> map;
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (it.value().canConvert<QDBusVariant>()) {
            it.value() = it.value().value<QDBusVariant>().variant();
        }
    }
    return map;
}
}

Thunderbolt::Thunderbolt(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(service, managerPath, managerInterface, QStringLiteral("DeviceAdded"), this, SLOT(onChanged()));
    bus.connect(service, managerPath, managerInterface, QStringLiteral("DeviceRemoved"), this, SLOT(onChanged()));
    // A device's status or stored flag changing, on whichever device path.
    bus.connect(service, QString(), properties, QStringLiteral("PropertiesChanged"), this, SLOT(onChanged()));
    reload();
}

void Thunderbolt::onChanged()
{
    reload();
}

void Thunderbolt::reload()
{
    m_controllerFound = findController();
    m_turnedOn = QFile::exists(turnedOnFile);
    m_driverLoaded = QFile::exists(QStringLiteral("/sys/module/thunderbolt"));
    const QVariantMap manager = allProperties(managerPath, managerInterface);
    m_available = !manager.isEmpty();
    const QString security = manager.value(QStringLiteral("SecurityLevel")).toString();
    m_firmwareOff = security == QLatin1String("dponly") || security == QLatin1String("usbonly");
    m_hasPorts = false;
    m_devices.clear();

    if (m_available) {
        auto message = QDBusMessage::createMethodCall(service, managerPath, managerInterface, QStringLiteral("ListDevices"));
        const QDBusMessage reply = QDBusConnection::systemBus().call(message, QDBus::Block, 3000);
        QList<QDBusObjectPath> paths;
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            reply.arguments().constFirst().value<QDBusArgument>() >> paths;
        }
        for (const QDBusObjectPath &path : std::as_const(paths)) {
            const QVariantMap device = allProperties(path.path(), deviceInterface);
            if (device.isEmpty()) {
                continue;
            }
            // Each Thunderbolt or USB4 controller in the PC is listed as a
            // "host" device, so a PC with none has no such ports.
            if (device.value(QStringLiteral("Type")).toString() == QLatin1String("host")) {
                m_hasPorts = true;
                continue;
            }
            const QString label = device.value(QStringLiteral("Label")).toString();
            m_devices.append(QVariantMap{
                {QStringLiteral("uid"), device.value(QStringLiteral("Uid"))},
                {QStringLiteral("name"), label.isEmpty() ? device.value(QStringLiteral("Name")) : QVariant(label)},
                {QStringLiteral("vendor"), device.value(QStringLiteral("Vendor"))},
                {QStringLiteral("status"), device.value(QStringLiteral("Status"))},
                {QStringLiteral("stored"), device.value(QStringLiteral("Stored"))},
            });
        }
        // A remembered device is listed even when the controller is not.
        m_hasPorts = m_hasPorts || !m_devices.isEmpty();
    }
    Q_EMIT changed();
}

void Thunderbolt::setBusy(const QString &uid)
{
    if (m_busy != uid) {
        m_busy = uid;
        Q_EMIT busyChanged();
    }
}

void Thunderbolt::call(const QString &uid, const QString &method, const QVariantList &arguments, const QString &failure)
{
    if (!m_busy.isEmpty()) {
        return;
    }
    setBusy(uid);
    auto message = QDBusMessage::createMethodCall(service, managerPath, managerInterface, method);
    message.setArguments(arguments);
    // boltd checks with polkit, which may need to ask for a password.
    message.setInteractiveAuthorizationAllowed(true);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 120000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, failure] {
        watcher->deleteLater();
        const QDBusPendingReply<> reply = *watcher;
        setBusy(QString());
        if (reply.isError()) {
            const QDBusError error = reply.error();
            Q_EMIT failed(failure, error.type() == QDBusError::AccessDenied ? tr("Only an administrator can do this.") : error.message());
        }
        reload();
    });
}

void Thunderbolt::allow(const QString &uid)
{
    // The policy and flags KDE's module enrols with: let the device in
    // again at start-up too, without a key challenge, which most devices
    // cannot answer.
    call(uid, QStringLiteral("EnrollDevice"), {uid, QStringLiteral("default"), QStringLiteral("boot | nokey")}, tr("The device was not allowed"));
}

void Thunderbolt::forget(const QString &uid)
{
    call(uid, QStringLiteral("ForgetDevice"), {uid}, tr("The device was not forgotten"));
}

void Thunderbolt::setTurnedOn(bool on)
{
    if (m_switching || !QFile::exists(helper)) {
        return;
    }
    m_switching = true;
    Q_EMIT switchingChanged();
    auto process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process, on](int code) {
        process->deleteLater();
        m_switching = false;
        Q_EMIT switchingChanged();
        if (code == 126 || code == 127) {
            Q_EMIT failed(tr("Nothing was changed"), tr("The password was not given."));
        } else if (code == 4) {
            Q_EMIT failed(tr("Thunderbolt didn't start"), tr("It will be on after a restart."));
        } else if (code == 5) {
            Q_EMIT failed(tr("Thunderbolt is still in use"), tr("It will be off after a restart."));
        } else if (code != 0) {
            Q_EMIT failed(on ? tr("Thunderbolt wasn't turned on") : tr("Thunderbolt wasn't turned off"), QString());
        }
        // boltd takes a moment to come up and list the controller.
        reload();
        QTimer::singleShot(1500, this, &Thunderbolt::reload);
    });
    process->start(QStringLiteral("pkexec"), {helper, on ? QStringLiteral("on") : QStringLiteral("off")});
}
