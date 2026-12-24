#include "devices.h"

#include "prompts.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>

#include <libudev.h>

#include <algorithm>
#include <iterator>

namespace
{
const QString notifications = QStringLiteral("org.freedesktop.Notifications");
const QString notificationsPath = QStringLiteral("/org/freedesktop/Notifications");
const QString bluez = QStringLiteral("org.bluez");
const QString bluezDeviceInterface = QStringLiteral("org.bluez.Device1");
const QString udisks = QStringLiteral("org.freedesktop.UDisks2");
// The UDI Solid gives a device found through udev, which KIO's mtp worker
// takes to find a phone.
const QString solidUdevPrefix = QStringLiteral("/org/kde/solid/udev");

// A driver gets this long to take a device before it is called not working.
constexpr int setupTries = 15;
// A Bluetooth device paired but never connected stops saying "Setting up".
constexpr int pairingSeconds = 60;
// Volumes on one disk arrive one by one; they are gathered for this long.
constexpr int gatherMs = 1500;

QString text(const char *value)
{
    return value ? QString::fromUtf8(value) : QString();
}

QString udevProperty(udev_device *device, const char *name)
{
    return text(udev_device_get_property_value(device, name));
}

QString attribute(udev_device *device, const char *name)
{
    return text(udev_device_get_sysattr_value(device, name)).trimmed();
}

QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.read(256)).trimmed();
}

// A name a device gave itself, fit for a toast's title.
QString clean(QString name)
{
    name.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    name = name.simplified();
    if (name.size() > 60) {
        name = name.left(60).trimmed();
    }
    return name;
}

// udev's ID_FS_LABEL_ENC, with \xNN for each byte it would not keep.
QString decodeLabel(const QString &encoded)
{
    QByteArray bytes;
    const QByteArray raw = encoded.toUtf8();
    for (int i = 0; i < raw.size(); ++i) {
        if (raw.at(i) == '\\' && i + 3 < raw.size() && raw.at(i + 1) == 'x') {
            bool ok = false;
            const int value = raw.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) {
                bytes.append(char(value));
                i += 3;
                continue;
            }
        }
        bytes.append(raw.at(i));
    }
    return QString::fromUtf8(bytes);
}

// A drive with no label is named by its size, as Files names it.
QString sizeName(qint64 bytes)
{
    if (bytes <= 0) {
        return QCoreApplication::translate("Devices", "USB drive");
    }
    double value = bytes / 1e9;
    QString unit = QCoreApplication::translate("Devices", "GB");
    if (value >= 1000) {
        value /= 1000;
        unit = QCoreApplication::translate("Devices", "TB");
    }
    const QLocale numbers = QLocale::system();
    QString number = numbers.toString(value, 'f', value < 10 ? 1 : 0);
    if (number.endsWith(numbers.decimalPoint() + QLatin1Char('0'))) {
        number.chop(numbers.decimalPoint().size() + 1);
    }
    return QCoreApplication::translate("Devices", "%1 %2 drive").arg(number, unit);
}

// udisks names a block device's object after its kernel name, with every
// byte outside [A-Za-z0-9] written as _ and two hex digits.
QString udisksPath(const QString &block)
{
    QString escaped;
    for (const char c : block.toUtf8()) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            escaped.append(QLatin1Char(c));
        } else {
            escaped.append(QStringLiteral("_%1").arg(uint(uchar(c)), 2, 16, QLatin1Char('0')));
        }
    }
    return QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + escaped;
}

QString autoPlayKey(const QString &kind)
{
    if (kind == QLatin1String("card")) {
        return QStringLiteral("MemoryCard");
    }
    if (kind == QLatin1String("phone")) {
        return QStringLiteral("Phone");
    }
    return QStringLiteral("Removable");
}

void openInFiles(const QString &location)
{
    QProcess::startDetached(QStringLiteral("wildos-files"), {location});
}

QString importer()
{
    return QStandardPaths::findExecutable(QStringLiteral("gwenview_importer"));
}

struct Interface {
    int cls = 0;
    int subclass = 0;
    QString driver;
};

// The interfaces of a USB device, from sysfs, with the driver each has.
QList<Interface> interfaces(const QString &syspath)
{
    QList<Interface> list;
    const QDir dir(syspath);
    const QStringList entries = dir.entryList({dir.dirName() + QStringLiteral(":*")}, QDir::Dirs);
    for (const QString &entry : entries) {
        Interface i;
        i.cls = readFile(dir.filePath(entry + QStringLiteral("/bInterfaceClass"))).toInt(nullptr, 16);
        i.subclass = readFile(dir.filePath(entry + QStringLiteral("/bInterfaceSubClass"))).toInt(nullptr, 16);
        const QFileInfo driver(dir.filePath(entry + QStringLiteral("/driver")));
        if (driver.exists()) {
            i.driver = QFileInfo(driver.symLinkTarget()).fileName();
        }
        list.append(i);
    }
    return list;
}

// The interfaces Windows would greet a device for: audio, HID, video, and
// the vendor interfaces Xbox controllers use. Storage, printers, phones and
// cameras have AutoPlay or the printer's own toast instead.
bool greeted(const Interface &i)
{
    return i.cls == 0x01 || i.cls == 0x03 || i.cls == 0x0e || (i.cls == 0xff && (i.subclass == 0x5d || i.subclass == 0x47));
}

bool handledElsewhere(const Interface &i)
{
    return i.cls == 0x06 || i.cls == 0x07 || i.cls == 0x08;
}
}

Devices::Devices(Prompts *prompts, QObject *parent)
    : QObject(parent)
    , m_prompts(prompts)
{
    connect(m_prompts, &Prompts::autoPlayChosen, this, &Devices::autoPlayChosen);
}

Devices::~Devices()
{
    if (m_monitor) {
        udev_monitor_unref(m_monitor);
    }
    if (m_udev) {
        udev_unref(m_udev);
    }
}

void Devices::watch()
{
    m_udev = udev_new();
    if (!m_udev) {
        return;
    }
    m_monitor = udev_monitor_new_from_netlink(m_udev, "udev");
    if (!m_monitor) {
        return;
    }
    udev_monitor_filter_add_match_subsystem_devtype(m_monitor, "usb", "usb_device");
    udev_monitor_filter_add_match_subsystem_devtype(m_monitor, "block", nullptr);
    if (udev_monitor_enable_receiving(m_monitor) < 0) {
        return;
    }
    auto *notifier = new QSocketNotifier(udev_monitor_get_fd(m_monitor), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &Devices::readUdev);

    QDBusConnection session = QDBusConnection::sessionBus();
    session.connect(notifications, notificationsPath, notifications, QStringLiteral("ActionInvoked"), this, SLOT(notificationAction(uint, QString)));
    session.connect(notifications, notificationsPath, notifications, QStringLiteral("NotificationClosed"), this, SLOT(notificationClosed(uint, uint)));
    QDBusConnection::systemBus().connect(bluez, QString(), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                                         SLOT(bluezChanged(QDBusMessage)));
    seed();
}

// The first time, everything already plugged in or paired counts as seen:
// only devices new to this PC are greeted, not the ones it came with.
void Devices::seed()
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("wildos-devicesrc"), KConfig::SimpleConfig, QStandardPaths::GenericStateLocation);
    KConfigGroup general(config, QStringLiteral("General"));
    if (general.readEntry("Seeded", false)) {
        return;
    }
    KConfigGroup seenGroup(config, QStringLiteral("Seen"));
    udev_enumerate *enumerate = udev_enumerate_new(m_udev);
    udev_enumerate_add_match_subsystem(enumerate, "usb");
    udev_enumerate_add_match_property(enumerate, "DEVTYPE", "usb_device");
    udev_enumerate_scan_devices(enumerate);
    udev_list_entry *entry;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(enumerate))
    {
        udev_device *device = udev_device_new_from_syspath(m_udev, udev_list_entry_get_name(entry));
        if (!device) {
            continue;
        }
        const QString serial = attribute(device, "serial");
        seenGroup.writeEntry(attribute(device, "idVendor") + QLatin1Char(':') + attribute(device, "idProduct") + (serial.isEmpty() ? QString() : QLatin1Char(':') + serial),
                             true);
        udev_device_unref(device);
    }
    udev_enumerate_unref(enumerate);

    auto message = QDBusMessage::createMethodCall(bluez, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    message.setAutoStartService(false);
    const QDBusMessage reply = QDBusConnection::systemBus().call(message, QDBus::Block, 2000);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QDBusArgument objects = reply.arguments().constFirst().value<QDBusArgument>();
        objects.beginMap();
        while (!objects.atEnd()) {
            QDBusObjectPath path;
            QMap<QString, QVariantMap> ifaces;
            objects.beginMapEntry();
            objects >> path >> ifaces;
            objects.endMapEntry();
            const QVariantMap device = ifaces.value(bluezDeviceInterface);
            if (device.value(QStringLiteral("Paired")).toBool()) {
                seenGroup.writeEntry(QStringLiteral("bt:") + device.value(QStringLiteral("Address")).toString(), true);
            }
        }
        objects.endMap();
    }
    general.writeEntry("Seeded", true);
    config->sync();
}

bool Devices::seen(const QString &key) const
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("wildos-devicesrc"), KConfig::SimpleConfig, QStandardPaths::GenericStateLocation);
    return KConfigGroup(config, QStringLiteral("Seen")).readEntry(key, false);
}

void Devices::remember(const QString &key)
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("wildos-devicesrc"), KConfig::SimpleConfig, QStandardPaths::GenericStateLocation);
    KConfigGroup(config, QStringLiteral("Seen")).writeEntry(key, true);
    config->sync();
}

void Devices::readUdev()
{
    while (udev_device *device = udev_monitor_receive_device(m_monitor)) {
        const QString action = text(udev_device_get_action(device));
        const QString subsystem = text(udev_device_get_subsystem(device));
        if (action == QLatin1String("add")) {
            if (subsystem == QLatin1String("usb")) {
                usbAdded(device);
            } else if (subsystem == QLatin1String("block")) {
                blockAdded(device);
            }
        } else if (action == QLatin1String("remove")) {
            removed(text(udev_device_get_syspath(device)));
        }
        udev_device_unref(device);
    }
}

void Devices::usbAdded(udev_device *device)
{
    const QString syspath = text(udev_device_get_syspath(device));
    // Phones and cameras: libmtp and libgphoto2 mark them.
    if (udevProperty(device, "ID_MTP_DEVICE") == QLatin1String("1") || udevProperty(device, "ID_GPHOTO2") == QLatin1String("1")) {
        Media media;
        media.kind = QStringLiteral("phone");
        media.syspath = syspath;
        media.name = clean(attribute(device, "product"));
        if (media.name.isEmpty()) {
            media.name = clean(udevProperty(device, "ID_MODEL_FROM_DATABASE"));
        }
        if (media.name.isEmpty()) {
            media.name = tr("Phone or camera");
        }
        media.url = udevProperty(device, "ID_MTP_DEVICE") == QLatin1String("1") ? QStringLiteral("mtp:udi=") + solidUdevPrefix + syspath + QLatin1Char('/')
                                                                              : QStringLiteral("camera:/");
        offer(media);
        return;
    }
    // A built-in camera, reader or keyboard can come back as new after
    // sleep; the port says it is part of the PC.
    if (attribute(device, "removable") == QLatin1String("fixed") || attribute(device, "bDeviceClass") == QLatin1String("09")) {
        return;
    }
    const QString serial = attribute(device, "serial");
    const QString key = attribute(device, "idVendor") + QLatin1Char(':') + attribute(device, "idProduct") + (serial.isEmpty() ? QString() : QLatin1Char(':') + serial);
    if (seen(key)) {
        return;
    }
    // Its interfaces and their drivers come a moment after the device.
    QTimer::singleShot(1000, this, [this, syspath, key] {
        checkUsb(syspath, key, 0);
    });
}

void Devices::checkUsb(const QString &syspath, const QString &key, int tries)
{
    const QString tag = QStringLiteral("device-") + key;
    if (!QFileInfo::exists(syspath)) {
        closeNotice(m_notices.value(tag));
        return;
    }
    const QList<Interface> all = interfaces(syspath);
    if (std::any_of(all.cbegin(), all.cend(), handledElsewhere)) {
        return;
    }
    QList<Interface> wanted;
    std::copy_if(all.cbegin(), all.cend(), std::back_inserter(wanted), greeted);
    if (wanted.isEmpty()) {
        return;
    }

    udev_device *device = udev_device_new_from_syspath(m_udev, syspath.toLocal8Bit().constData());
    if (!device) {
        return;
    }
    QString name = clean(attribute(device, "product"));
    if (name.isEmpty()) {
        name = clean(udevProperty(device, "ID_MODEL_FROM_DATABASE"));
    }
    // What it is, for the toast's picture: by its interfaces, then by what
    // its input devices say they are.
    auto has = [&wanted](int cls) {
        return std::any_of(wanted.cbegin(), wanted.cend(), [cls](const Interface &i) {
            return i.cls == cls;
        });
    };
    QString icon = QStringLiteral("input-keyboard");
    if (has(0x0e)) {
        icon = QStringLiteral("camera-web");
    } else if (has(0x01)) {
        icon = QStringLiteral("audio-headset");
    } else if (has(0xff)) {
        icon = QStringLiteral("input-gaming");
    } else {
        bool mouse = false;
        bool keyboard = false;
        udev_enumerate *enumerate = udev_enumerate_new(m_udev);
        udev_enumerate_add_match_parent(enumerate, device);
        udev_enumerate_add_match_subsystem(enumerate, "input");
        udev_enumerate_scan_devices(enumerate);
        udev_list_entry *entry;
        udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(enumerate))
        {
            udev_device *input = udev_device_new_from_syspath(m_udev, udev_list_entry_get_name(entry));
            if (!input) {
                continue;
            }
            if (udevProperty(input, "ID_INPUT_JOYSTICK") == QLatin1String("1")) {
                icon = QStringLiteral("input-gaming");
            } else if (udevProperty(input, "ID_INPUT_TABLET") == QLatin1String("1")) {
                icon = QStringLiteral("input-tablet");
            }
            mouse = mouse || udevProperty(input, "ID_INPUT_MOUSE") == QLatin1String("1");
            keyboard = keyboard || udevProperty(input, "ID_INPUT_KEYBOARD") == QLatin1String("1");
            udev_device_unref(input);
        }
        udev_enumerate_unref(enumerate);
        if (icon == QLatin1String("input-keyboard") && mouse && !keyboard) {
            icon = QStringLiteral("input-mouse");
        }
    }
    udev_device_unref(device);

    if (tries == 0) {
        notify(tag, icon, name.isEmpty() ? tr("Setting up a device") : tr("Setting up %1").arg(name), tr("This takes a few seconds."));
        QTimer::singleShot(1500, this, [this, syspath, key] {
            checkUsb(syspath, key, 1);
        });
        return;
    }
    const bool ready = std::all_of(wanted.cbegin(), wanted.cend(), [](const Interface &i) {
        return !i.driver.isEmpty();
    });
    if (ready) {
        notify(tag, icon, name.isEmpty() ? tr("Your device is ready") : tr("%1 is ready").arg(name), tr("It's set up and ready to go."));
        remember(key);
        return;
    }
    if (tries < setupTries) {
        QTimer::singleShot(1000, this, [this, syspath, key, tries] {
            checkUsb(syspath, key, tries + 1);
        });
        return;
    }
    notify(tag, icon, name.isEmpty() ? tr("Your device might not work") : tr("%1 might not work").arg(name),
           tr("Loomra OS couldn't find a driver for it."));
    remember(key);
}

void Devices::blockAdded(udev_device *device)
{
    if (udevProperty(device, "ID_FS_USAGE") != QLatin1String("filesystem") || udevProperty(device, "UDISKS_IGNORE") == QLatin1String("1")) {
        return;
    }
    udev_device *disk = text(udev_device_get_devtype(device)) == QLatin1String("disk") ? device
                                                                                      : udev_device_get_parent_with_subsystem_devtype(device, "block", "disk");
    if (!disk) {
        return;
    }
    const QString diskName = text(udev_device_get_sysname(disk));
    // Built-in eMMC storage is an mmcblk too, told apart by its boot areas.
    if (QFileInfo::exists(QStringLiteral("/sys/block/%1boot0").arg(diskName))) {
        return;
    }
    const bool card = diskName.startsWith(QLatin1String("mmcblk")) || udevProperty(disk, "ID_DRIVE_FLASH_SD") == QLatin1String("1")
        || udevProperty(disk, "ID_DRIVE_MEDIA_FLASH_SD") == QLatin1String("1") || udevProperty(disk, "ID_DRIVE_FLASH_CF") == QLatin1String("1")
        || udevProperty(disk, "ID_DRIVE_FLASH_MS") == QLatin1String("1") || udevProperty(disk, "ID_DRIVE_FLASH_SM") == QLatin1String("1");
    const bool removable = card || udevProperty(disk, "ID_BUS") == QLatin1String("usb") || attribute(disk, "removable") == QLatin1String("1");
    if (!removable) {
        return;
    }

    Volume volume;
    volume.sysname = text(udev_device_get_sysname(device));
    volume.syspath = text(udev_device_get_syspath(device));
    volume.size = attribute(device, "size").toLongLong() * 512;
    volume.card = card;
    volume.name = clean(decodeLabel(udevProperty(device, "ID_FS_LABEL_ENC")));
    if (volume.name.isEmpty()) {
        volume.name = sizeName(volume.size);
    }
    const QString diskPath = text(udev_device_get_syspath(disk));
    const bool first = !m_disks.contains(diskPath);
    m_disks[diskPath].append(volume);
    if (!first) {
        return;
    }
    QTimer::singleShot(gatherMs, this, [this, diskPath] {
        const QList<Volume> volumes = m_disks.take(diskPath);
        if (volumes.isEmpty()) {
            return;
        }
        const Volume largest = *std::max_element(volumes.cbegin(), volumes.cend(), [](const Volume &a, const Volume &b) {
            return a.size < b.size;
        });
        if (!QFileInfo::exists(largest.syspath)) {
            return;
        }
        Media media;
        media.kind = largest.card ? QStringLiteral("card") : QStringLiteral("removable");
        media.name = largest.name;
        media.block = largest.sysname;
        media.syspath = largest.syspath;
        offer(media);
    });
}

void Devices::removed(const QString &syspath)
{
    for (auto it = m_media.begin(); it != m_media.end();) {
        if (it->syspath == syspath) {
            closeNotice(it->notice);
            m_prompts->cancelAutoPlay(it.key());
            it = m_media.erase(it);
        } else {
            ++it;
        }
    }
}

void Devices::offer(const Media &media)
{
    KSharedConfigPtr config = KSharedConfig::openConfig(autoPlayFile());
    config->reparseConfiguration();
    const KConfigGroup group(config, QStringLiteral("AutoPlay"));
    if (!group.readEntry("Enabled", true)) {
        return;
    }
    const QString choice = group.readEntry(autoPlayKey(media.kind), QStringLiteral("ask"));
    if (choice == QLatin1String("none")) {
        return;
    }
    if (choice != QLatin1String("ask")) {
        act(media, choice);
        return;
    }
    const int token = m_nextToken++;
    m_media.insert(token, media);
    const QString body = media.kind == QLatin1String("card") ? tr("Select to choose what happens with memory cards.")
        : media.kind == QLatin1String("phone")               ? tr("Select to choose what happens with this device.")
                                                             : tr("Select to choose what happens with removable drives.");
    const QString icon = media.kind == QLatin1String("card") ? QStringLiteral("media-flash")
        : media.kind == QLatin1String("phone")               ? QStringLiteral("phone")
                                                             : QStringLiteral("drive-removable-media");
    notify(QStringLiteral("autoplay-%1").arg(token), icon, media.name, body, {QStringLiteral("default"), tr("Choose")});
}

void Devices::notificationAction(uint id, const QString &key)
{
    if (key != QLatin1String("default") || id == 0) {
        return;
    }
    for (auto it = m_media.begin(); it != m_media.end(); ++it) {
        if (it->notice != id) {
            continue;
        }
        const int token = it.key();
        const Media media = *it;
        if (media.kind == QLatin1String("phone")) {
            m_prompts->showAutoPlay({{QStringLiteral("token"), token},
                                     {QStringLiteral("name"), media.name},
                                     {QStringLiteral("kind"), media.kind},
                                     {QStringLiteral("canImport"), true}});
            return;
        }
        // Mounted first, so the chooser only offers importing when there
        // are photos (a DCIM folder) to import.
        mount(media.block, [this, token](const QString &path) {
            auto found = m_media.find(token);
            if (found == m_media.end()) {
                return;
            }
            found->mountPath = path;
            m_prompts->showAutoPlay({{QStringLiteral("token"), token},
                                     {QStringLiteral("name"), found->name},
                                     {QStringLiteral("kind"), found->kind},
                                     {QStringLiteral("canImport"), !path.isEmpty() && QFileInfo(path + QStringLiteral("/DCIM")).isDir()}});
        });
        return;
    }
}

void Devices::notificationClosed(uint id, uint)
{
    for (auto it = m_notices.begin(); it != m_notices.end();) {
        if (it.value() == id) {
            it = m_notices.erase(it);
        } else {
            ++it;
        }
    }
}

void Devices::autoPlayChosen(int token, const QString &choice, bool always)
{
    const Media media = m_media.take(token);
    if (media.kind.isEmpty()) {
        return;
    }
    closeNotice(media.notice);
    if (always) {
        KSharedConfigPtr config = KSharedConfig::openConfig(autoPlayFile());
        KConfigGroup group(config, QStringLiteral("AutoPlay"));
        group.writeEntry(autoPlayKey(media.kind), choice, KConfig::Notify);
        config->sync();
    }
    act(media, choice);
}

void Devices::act(const Media &media, const QString &choice)
{
    if (choice != QLatin1String("open") && choice != QLatin1String("import")) {
        return;
    }
    if (media.kind == QLatin1String("phone")) {
        const QString photos = importer();
        if (choice == QLatin1String("import") && !photos.isEmpty()) {
            QProcess::startDetached(photos, {media.url});
        } else {
            openInFiles(media.url);
        }
        return;
    }
    const QString name = media.name;
    mount(media.block, [this, choice, name](const QString &path) {
        if (path.isEmpty()) {
            notify(QStringLiteral("autoplay-failed"), QStringLiteral("drive-removable-media"), tr("%1 couldn't be opened").arg(name),
                   tr("Try unplugging it and plugging it back in."));
            return;
        }
        const QString dcim = path + QStringLiteral("/DCIM");
        const bool photos = QFileInfo(dcim).isDir();
        const QString photoImporter = importer();
        if (choice == QLatin1String("import") && photos && !photoImporter.isEmpty()) {
            QProcess::startDetached(photoImporter, {dcim});
        } else {
            openInFiles(choice == QLatin1String("import") && photos ? dcim : path);
        }
    });
}

// Through udisks, as Files mounts a drive; one already mounted (by
// Plasma's automounter, or Files) is found where it is.
void Devices::mount(const QString &block, std::function<void(const QString &)> done)
{
    const QString path = udisksPath(block);
    auto message = QDBusMessage::createMethodCall(udisks, path, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
    message << QVariantMap();
    // Long enough for a password prompt, should polkit ask for one.
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 120000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [path, done, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QString> reply = *watcher;
        if (!reply.isError()) {
            done(reply.value());
            return;
        }
        auto get = QDBusMessage::createMethodCall(udisks, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        get << QStringLiteral("org.freedesktop.UDisks2.Filesystem") << QStringLiteral("MountPoints");
        const QDBusMessage points = QDBusConnection::systemBus().call(get, QDBus::Block, 3000);
        QString mounted;
        if (points.type() == QDBusMessage::ReplyMessage && !points.arguments().isEmpty()) {
            const QDBusArgument list = points.arguments().constFirst().value<QDBusVariant>().variant().value<QDBusArgument>();
            list.beginArray();
            while (!list.atEnd()) {
                QByteArray point;
                list >> point;
                if (mounted.isEmpty()) {
                    mounted = QString::fromLocal8Bit(point.constData());
                }
            }
            list.endArray();
        }
        done(mounted);
    });
}

void Devices::notify(const QString &tag, const QString &icon, const QString &title, const QString &body, const QStringList &actions)
{
    auto message = QDBusMessage::createMethodCall(notifications, notificationsPath, notifications, QStringLiteral("Notify"));
    const QString app = tag.startsWith(QLatin1String("autoplay-")) ? tr("AutoPlay") : QStringLiteral("Loomra OS");
    message << app << m_notices.value(tag) << icon << title << body.toHtmlEscaped() << actions << QVariantMap() << int(-1);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, tag, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError()) {
            return;
        }
        m_notices.insert(tag, reply.value());
        if (tag.startsWith(QLatin1String("autoplay-"))) {
            auto found = m_media.find(tag.section(QLatin1Char('-'), 1).toInt());
            if (found != m_media.end()) {
                found->notice = reply.value();
            }
        }
    });
}

void Devices::closeNotice(uint id)
{
    if (id == 0) {
        return;
    }
    auto message = QDBusMessage::createMethodCall(notifications, notificationsPath, notifications, QStringLiteral("CloseNotification"));
    message << id;
    QDBusConnection::sessionBus().asyncCall(message);
}

void Devices::printerNotice(const QString &tag, const QString &stage, const QString &name)
{
    static const QRegularExpression tagPattern(QStringLiteral("^[0-9a-f]{1,16}$"));
    const QString printer = clean(name);
    if (!tagPattern.match(tag).hasMatch() || printer.isEmpty()) {
        return;
    }
    const QString key = QStringLiteral("printer-") + tag;
    const QString icon = QStringLiteral("printer");
    if (stage == QLatin1String("setting-up")) {
        notify(key, icon, tr("Setting up %1").arg(printer), tr("Getting its driver. This takes a minute or two."));
    } else if (stage == QLatin1String("failed")) {
        notify(key, icon, tr("%1 couldn't be set up").arg(printer),
               tr("Loomra OS couldn't download its driver. Check you're online, then unplug the printer and plug it back in."));
    } else if (stage == QLatin1String("ready")) {
        notify(key, icon, tr("%1 is ready").arg(printer), tr("It's set up and ready to print."));
    } else if (stage == QLatin1String("has-driver")) {
        notify(key, icon, tr("%1 has its driver").arg(printer), tr("Finish setting it up in Settings, Printers and scanners."));
    }
}

void Devices::bluezChanged(const QDBusMessage &message)
{
    const QList<QVariant> args = message.arguments();
    if (args.size() < 2 || args.at(0).toString() != bluezDeviceInterface) {
        return;
    }
    const QVariantMap changed = qdbus_cast<QVariantMap>(args.at(1));
    if (!changed.contains(QStringLiteral("Paired")) && !changed.contains(QStringLiteral("Connected")) && !changed.contains(QStringLiteral("ServicesResolved"))) {
        return;
    }
    const QString path = message.path();
    auto get = QDBusMessage::createMethodCall(bluez, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    get << bluezDeviceInterface;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(get, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, path, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *watcher;
        if (!reply.isError()) {
            bluezDevice(path, reply.value());
        }
    });
}

void Devices::bluezDevice(const QString &path, const QVariantMap &properties)
{
    const QString address = properties.value(QStringLiteral("Address")).toString();
    if (address.isEmpty() || !properties.value(QStringLiteral("Paired")).toBool()) {
        return;
    }
    const QString key = QStringLiteral("bt:") + address;
    if (seen(key)) {
        return;
    }
    QString name = clean(properties.value(QStringLiteral("Alias")).toString());
    QString icon = properties.value(QStringLiteral("Icon")).toString();
    if (icon.isEmpty()) {
        icon = QStringLiteral("preferences-system-bluetooth");
    }
    const QString tag = QStringLiteral("bt-") + address;
    if (!m_pairing.contains(path)) {
        m_pairing.insert(path, name);
        notify(tag, icon, name.isEmpty() ? tr("Setting up a device") : tr("Setting up %1").arg(name), tr("This takes a few seconds."));
        QTimer::singleShot(pairingSeconds * 1000, this, [this, path, tag] {
            if (m_pairing.remove(path)) {
                closeNotice(m_notices.value(tag));
            }
        });
    }
    if (properties.value(QStringLiteral("Connected")).toBool() && properties.value(QStringLiteral("ServicesResolved")).toBool()) {
        m_pairing.remove(path);
        notify(tag, icon, name.isEmpty() ? tr("Your device is ready") : tr("%1 is ready").arg(name), tr("It's set up and ready to go."));
        remember(key);
    }
}
