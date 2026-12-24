#include "inputdevices.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>

#include <KConfigGroup>
#include <KSharedConfig>

namespace
{
const QString service = QStringLiteral("org.kde.KWin");
const QString managerPath = QStringLiteral("/org/kde/KWin/InputDevice");
const QString managerInterface = QStringLiteral("org.kde.KWin.InputDeviceManager");
const QString deviceInterface = QStringLiteral("org.kde.KWin.InputDevice");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

QVariant unwrap(const QVariant &value)
{
    if (value.canConvert<QDBusVariant>()) {
        return value.value<QDBusVariant>().variant();
    }
    return value;
}

// Read fresh each time: KWin writes the same file as devices change.
KSharedConfigPtr freshConfig(const QString &name)
{
    KSharedConfigPtr config = KSharedConfig::openConfig(name, KConfig::NoGlobals);
    config->reparseConfiguration();
    return config;
}

// What kcm_mouse sends (SettingsChanged, SETTINGS_MOUSE). KWin rereads
// kcminputrc and applies it to every pointer again, and Qt and GTK apps
// reread the double-click time.
void announceMouseChange()
{
    auto message = QDBusMessage::createSignal(QStringLiteral("/KGlobalSettings"), QStringLiteral("org.kde.KGlobalSettings"), QStringLiteral("notifyChange"));
    message << 3 << 0;
    QDBusConnection::sessionBus().send(message);
}

QVariantMap allProperties(const QString &path)
{
    auto message = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("GetAll"));
    message << deviceInterface;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    QVariantMap map;
    const QDBusArgument arg = reply.arguments().constFirst().value<QDBusArgument>();
    arg >> map;
    for (auto it = map.begin(); it != map.end(); ++it) {
        it.value() = unwrap(it.value());
    }
    return map;
}
}

InputDevices::InputDevices(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(service, managerPath, managerInterface, QStringLiteral("deviceAdded"), this, SLOT(onDevicesChanged()));
    bus.connect(service, managerPath, managerInterface, QStringLiteral("deviceRemoved"), this, SLOT(onDevicesChanged()));
    reload();
}

void InputDevices::onDevicesChanged()
{
    reload();
}

void InputDevices::reload()
{
    auto message = QDBusMessage::createMethodCall(service, managerPath, properties, QStringLiteral("Get"));
    message << managerInterface << QStringLiteral("devicesSysNames");
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
    QStringList names;
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        names = unwrap(reply.arguments().constFirst()).toStringList();
    }

    m_mice.clear();
    m_touchpads.clear();
    m_touchscreens.clear();
    m_pens.clear();
    for (const QString &name : std::as_const(names)) {
        QVariantMap device = allProperties(managerPath + QLatin1Char('/') + name);
        if (device.isEmpty()) {
            continue;
        }
        device.insert(QStringLiteral("sysName"), name);
        if (device.value(QStringLiteral("touchpad")).toBool()) {
            m_touchpads << device;
        } else if (device.value(QStringLiteral("touch")).toBool()) {
            m_touchscreens << device;
        } else if (device.value(QStringLiteral("tabletTool")).toBool()) {
            // The pen side of a tablet; its buttons pad is a separate device
            // with nothing a person maps or flips.
            m_pens << device;
        } else if (device.value(QStringLiteral("pointer")).toBool() && !device.value(QStringLiteral("tabletTool")).toBool()) {
            m_mice << device;
        }
    }
    Q_EMIT changed();
}

void InputDevices::set(const QString &kind, const QString &property, const QVariant &value)
{
    const QVariantList &list = kind == QLatin1String("touchpad") ? m_touchpads : m_mice;
    for (const QVariant &entry : list) {
        const QString sysName = entry.toMap().value(QStringLiteral("sysName")).toString();
        auto message = QDBusMessage::createMethodCall(service, managerPath + QLatin1Char('/') + sysName, properties, QStringLiteral("Set"));
        message << deviceInterface << property << QVariant::fromValue(QDBusVariant(value));
        QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
    }
    reload();
}

void InputDevices::setDevice(const QString &sysName, const QString &property, const QVariant &value)
{
    auto message = QDBusMessage::createMethodCall(service, managerPath + QLatin1Char('/') + sysName, properties, QStringLiteral("Set"));
    message << deviceInterface << property << QVariant::fromValue(QDBusVariant(value));
    QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
    reload();
}

bool InputDevices::leftHanded() const
{
    const KSharedConfigPtr config = freshConfig(QStringLiteral("kcminputrc"));
    const KConfigGroup pointer = config->group(QStringLiteral("Libinput")).group(QStringLiteral("Defaults")).group(QStringLiteral("Pointer"));
    if (pointer.hasKey("LeftHanded")) {
        return pointer.readEntry("LeftHanded", false);
    }
    // Chosen before the choice was saved for all devices: each device kept
    // its own, so the first one that can flip says what was picked.
    for (const QVariantList *list : {&m_mice, &m_touchpads}) {
        for (const QVariant &entry : *list) {
            const QVariantMap device = entry.toMap();
            if (device.value(QStringLiteral("supportsLeftHanded")).toBool()) {
                return device.value(QStringLiteral("leftHanded")).toBool();
            }
        }
    }
    return false;
}

void InputDevices::setLeftHanded(bool on)
{
    // KWin gives these defaults to any pointer or touchpad without a
    // setting of its own, when it starts and when one is plugged in. A
    // touchpad reads the Touchpad group, since Loomra OS ships one.
    KSharedConfigPtr config = freshConfig(QStringLiteral("kcminputrc"));
    KConfigGroup libinput = config->group(QStringLiteral("Libinput"));
    KConfigGroup defaults = libinput.group(QStringLiteral("Defaults"));
    defaults.group(QStringLiteral("Pointer")).writeEntry("LeftHanded", on);
    defaults.group(QStringLiteral("Touchpad")).writeEntry("LeftHanded", on);
    // A device's own saved choice outranks the defaults, so one set before
    // and not plugged in now would come back the old way: those go, and
    // every device follows the one choice, as on Windows. The groups are
    // [Libinput][vendor][product][name].
    const QStringList vendors = libinput.groupList();
    for (const QString &vendor : vendors) {
        if (vendor == QLatin1String("Defaults")) {
            continue;
        }
        KConfigGroup vendorGroup = libinput.group(vendor);
        const QStringList products = vendorGroup.groupList();
        for (const QString &product : products) {
            KConfigGroup productGroup = vendorGroup.group(product);
            const QStringList names = productGroup.groupList();
            for (const QString &name : names) {
                KConfigGroup device = productGroup.group(name);
                if (device.hasKey("LeftHanded")) {
                    device.deleteEntry("LeftHanded");
                }
            }
        }
    }
    config->sync();
    announceMouseChange();

    // The devices there now change at once whether or not KWin has reread
    // the file yet.
    for (const QVariantList *list : {&m_mice, &m_touchpads}) {
        for (const QVariant &entry : *list) {
            const QVariantMap device = entry.toMap();
            if (!device.value(QStringLiteral("supportsLeftHanded")).toBool()) {
                continue;
            }
            auto message = QDBusMessage::createMethodCall(service, managerPath + QLatin1Char('/') + device.value(QStringLiteral("sysName")).toString(), properties,
                                                          QStringLiteral("Set"));
            message << deviceInterface << QStringLiteral("leftHanded") << QVariant::fromValue(QDBusVariant(on));
            QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
        }
    }
    reload();
}

void InputDevices::setPointerSpeed(double speed)
{
    KSharedConfigPtr config = freshConfig(QStringLiteral("kcminputrc"));
    config->group(QStringLiteral("Libinput")).group(QStringLiteral("Defaults")).group(QStringLiteral("Pointer")).writeEntry("PointerAcceleration", QString::number(speed, 'f', 3));
    config->sync();

    for (const QVariant &entry : std::as_const(m_mice)) {
        const QVariantMap device = entry.toMap();
        if (!device.value(QStringLiteral("supportsPointerAcceleration")).toBool()) {
            continue;
        }
        auto message = QDBusMessage::createMethodCall(service, managerPath + QLatin1Char('/') + device.value(QStringLiteral("sysName")).toString(), properties,
                                                      QStringLiteral("Set"));
        message << deviceInterface << QStringLiteral("pointerAcceleration") << QVariant::fromValue(QDBusVariant(speed));
        QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
    }
    reload();
}

int InputDevices::doubleClickInterval() const
{
    return freshConfig(QStringLiteral("kdeglobals"))->group(QStringLiteral("KDE")).readEntry("DoubleClickInterval", 400);
}

void InputDevices::setDoubleClickInterval(int milliseconds)
{
    KSharedConfigPtr config = freshConfig(QStringLiteral("kdeglobals"));
    config->group(QStringLiteral("KDE")).writeEntry("DoubleClickInterval", qBound(200, milliseconds, 900), KConfig::Notify);
    config->sync();
    announceMouseChange();
    Q_EMIT changed();
}

bool InputDevices::singleClick() const
{
    return freshConfig(QStringLiteral("kdeglobals"))->group(QStringLiteral("KDE")).readEntry("SingleClick", false);
}

void InputDevices::setSingleClick(bool on)
{
    KSharedConfigPtr config = freshConfig(QStringLiteral("kdeglobals"));
    config->group(QStringLiteral("KDE")).writeEntry("SingleClick", on, KConfig::Notify);
    config->sync();
    // Running Qt apps reread SingleClick on the same notice as the
    // double-click time.
    announceMouseChange();
    Q_EMIT changed();
}

QString InputDevices::underlineTitles() const
{
    const QString when = freshConfig(QStringLiteral("wildosfilesrc"))->group(QStringLiteral("View")).readEntry("UnderlineTitles", QStringLiteral("hover"));
    return when == QLatin1String("always") ? when : QStringLiteral("hover");
}

void InputDevices::setUnderlineTitles(const QString &when)
{
    KSharedConfigPtr config = freshConfig(QStringLiteral("wildosfilesrc"));
    config->group(QStringLiteral("View")).writeEntry("UnderlineTitles", when == QLatin1String("always") ? QStringLiteral("always") : QStringLiteral("hover"), KConfig::Notify);
    config->sync();
    Q_EMIT changed();
}
