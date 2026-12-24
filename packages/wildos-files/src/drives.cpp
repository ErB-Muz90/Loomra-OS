#include "drives.h"
#include "regionlocale.h"
#include "clouddrives.h"
#include "driveformat.h"

#include <algorithm>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QFutureWatcher>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QtConcurrent>
#include <QMimeDatabase>
#include <QTimer>
#include <unistd.h>
#include <QLocale>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <KConfigGroup>
#include <KIO/AuthInfo>
#include <KPasswdServerClient>
#include <KSharedConfig>
#include <QIcon>
#include <KProtocolInfo>
#include <QUrl>
#include <QStorageInfo>
#include <Solid/Block>
#include <Solid/Device>
#include <Solid/DeviceNotifier>
#include <Solid/NetworkShare>
#include <Solid/OpticalDisc>
#include <Solid/OpticalDrive>
#include <Solid/PortableMediaPlayer>
#include <Solid/StorageAccess>
#include <Solid/StorageDrive>
#include <Solid/StorageVolume>

namespace
{
const QString udisks = QStringLiteral("org.freedesktop.UDisks2");
const QString loopIface = QStringLiteral("org.freedesktop.UDisks2.Loop");
const QString filesystemIface = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString propertiesIface = QStringLiteral("org.freedesktop.DBus.Properties");

QVariant udisksProperty(const QString &object, const QString &iface, const QString &name)
{
    QDBusMessage get = QDBusMessage::createMethodCall(udisks, object, propertiesIface, QStringLiteral("Get"));
    get << iface << name;
    const QDBusReply<QDBusVariant> reply = QDBusConnection::systemBus().call(get, QDBus::Block, 2000);
    return reply.isValid() ? reply.value().variant() : QVariant();
}

// The file a loop device was set up from, when this person set it up:
// Files' own disc images, not the system's loop devices.
QString imageBehind(const QString &object)
{
    if (udisksProperty(object, loopIface, QStringLiteral("SetupByUID")).toUInt() != getuid()) {
        return {};
    }
    QByteArray file = udisksProperty(object, loopIface, QStringLiteral("BackingFile")).toByteArray();
    while (file.endsWith('\0')) {
        file.chop(1);
    }
    return QString::fromLocal8Bit(file);
}
bool userMountPath(const QString &path)
{
    // Places a desktop mounts things for people. Everything else that is
    // mounted (/boot, /home on its own partition, /var) is part of the
    // system and stays out of sight, like the hidden partitions on Windows.
    static const QStringList roots = {QStringLiteral("/media/"), QStringLiteral("/run/media/"), QStringLiteral("/mnt/")};
    for (const QString &root : roots) {
        if (path.startsWith(root)) {
            return true;
        }
    }
    return false;
}

// Whether a block device sits on a LUKS container, directly or through
// LVM: device mapper names its crypt targets CRYPT-LUKS..., and every
// layer lists what it is built on under slaves/.
bool onLuks(const QString &sysName, int depth = 0)
{
    if (depth > 4 || sysName.isEmpty()) {
        return false;
    }
    QFile uuid(QStringLiteral("/sys/class/block/%1/dm/uuid").arg(sysName));
    if (uuid.open(QIODevice::ReadOnly) && uuid.readAll().startsWith("CRYPT-LUKS")) {
        return true;
    }
    const QStringList slaves = QDir(QStringLiteral("/sys/class/block/%1/slaves").arg(sysName)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &slave : slaves) {
        if (onLuks(slave, depth + 1)) {
            return true;
        }
    }
    return false;
}

bool rootEncrypted()
{
    // /dev/mapper/luks-... is a link to /dev/dm-N, whose name /sys uses.
    const QString device = QString::fromLocal8Bit(QStorageInfo(QStringLiteral("/")).device());
    return onLuks(QFileInfo(QFileInfo(device).canonicalFilePath()).fileName());
}

bool removableDevice(const Solid::Device &device)
{
    for (Solid::Device parent = device.parent(); device.isValid() && parent.isValid(); parent = parent.parent()) {
        if (auto storage = parent.as<Solid::StorageDrive>()) {
            return storage->isRemovable() || storage->isHotpluggable();
        }
    }
    return false;
}

bool isNtfs(const QString &fsType)
{
    return fsType == QLatin1String("ntfs") || fsType == QLatin1String("ntfs3") || fsType == QLatin1String("ntfs-3g");
}

// A network drive by its share and server, as Windows names one:
// "Media (nas)" for smb://nas/Media. Without an address, the folder it is
// mounted on.
QString shareName(const QUrl &url, const QString &mountPath)
{
    const QString share = url.path().section(QLatin1Char('/'), -1, -1, QString::SectionSkipEmpty);
    if (!share.isEmpty() && !url.host().isEmpty()) {
        return QCoreApplication::translate("Drives", "%1 (%2)").arg(share, url.host());
    }
    if (!share.isEmpty()) {
        return share;
    }
    if (!url.host().isEmpty()) {
        return url.host();
    }
    return QFileInfo(mountPath).fileName();
}

const char networkGroup[] = "Network drives";
const char networkKey[] = "Addresses";
const QString shareHelper = QStringLiteral("/usr/libexec/wildos/network-drive");

QByteArray unescapeMount(const QByteArray &field)
{
    // mountinfo writes a space as \040, and so on.
    QByteArray out;
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()) {
            bool ok = false;
            const int value = field.mid(i + 1, 3).toInt(&ok, 8);
            if (ok) {
                out.append(char(value));
                i += 3;
                continue;
            }
        }
        out.append(field[i]);
    }
    return out;
}

// Where SMB shares are mounted now, read without touching the shares
// themselves, so a NAS that has gone away never holds up Files.
QSet<QString> smbMounts()
{
    QSet<QString> points;
    QFile file(QStringLiteral("/proc/self/mountinfo"));
    if (!file.open(QIODevice::ReadOnly)) {
        return points;
    }
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray &line : lines) {
        const qsizetype dash = line.indexOf(" - ");
        if (dash < 0) {
            continue;
        }
        const QList<QByteArray> tail = line.mid(dash + 3).split(' ');
        if (tail.isEmpty() || (tail[0] != "cifs" && tail[0] != "smb3")) {
            continue;
        }
        const QList<QByteArray> fields = line.left(dash).split(' ');
        if (fields.size() >= 5) {
            points.insert(QString::fromUtf8(unescapeMount(fields[4])));
        }
    }
    return points;
}

QString shareText(const QUrl &url)
{
    return QStringLiteral("\\\\") + url.host() + url.path().replace(QLatin1Char('/'), QLatin1Char('\\'));
}

// The share's path on its server: "Media" or "Media/Films".
QString sharePath(const QUrl &url)
{
    return url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts).join(QLatin1Char('/'));
}

// Share names are not case sensitive, so \\nas\Media and \\nas\media are
// one drive, as data/network-drive counts them.
bool sameShare(const QUrl &a, const QUrl &b)
{
    return a.scheme() == b.scheme() && a.host().compare(b.host(), Qt::CaseInsensitive) == 0
        && sharePath(a).compare(sharePath(b), Qt::CaseInsensitive) == 0;
}

// The server as data/network-drive writes it in a folder's name: lower
// case, no trailing dot, and an address such as 10.1 as 10.0.0.1.
QString shareServer(const QUrl &url)
{
    QString host = url.host().toLower();
    while (host.endsWith(QLatin1Char('.'))) {
        host.chop(1);
    }
    QHostAddress address;
    if (address.setAddress(host) && address.protocol() == QAbstractSocket::IPv4Protocol) {
        return address.toString();
    }
    return host;
}

const char foldersGroup[] = "Network drive folders";

// Folders are kept by a hash of the address: a share's path can hold
// characters KConfig reads specially in a key.
QString folderKey(const QUrl &url)
{
    return QString::fromLatin1(QCryptographicHash::hash(url.toString().toUtf8(), QCryptographicHash::Sha1).toHex());
}

QString sizeName(qint64 bytes)
{
    if (bytes <= 0) {
        return QCoreApplication::translate("Drives", "Drive");
    }
    // Drives are sold in decimal sizes, so a 500 GB stick reads 500 GB.
    double value = bytes / 1e9;
    QString unit = QCoreApplication::translate("Drives", "GB");
    if (value >= 1000) {
        value /= 1000;
        unit = QCoreApplication::translate("Drives", "TB");
    }
    const QLocale numbers = RegionLocale::numeric();
    QString number = numbers.toString(value, 'f', value < 10 ? 1 : 0);
    if (number.endsWith(numbers.decimalPoint() + QLatin1Char('0'))) {
        number.chop(numbers.decimalPoint().size() + 1);
    }
    return QCoreApplication::translate("Drives", "%1 %2 drive").arg(number, unit);
}
}

Drives *Drives::instance()
{
    static Drives *drives = new Drives;
    return drives;
}

Drives::Drives(QObject *parent)
    : QObject(parent)
{
    connect(this, &Drives::changed, this, [this] {
        m_dirty = true;
    });
    auto notifier = Solid::DeviceNotifier::instance();
    connect(notifier, &Solid::DeviceNotifier::deviceAdded, this, [this](const QString &udi) {
        watch(udi);
        Q_EMIT changed();
    });
    connect(notifier, &Solid::DeviceNotifier::deviceRemoved, this, &Drives::changed);
    const auto devices = Solid::Device::listFromType(Solid::DeviceInterface::StorageAccess);
    for (const Solid::Device &device : devices) {
        watch(device.udi());
    }
    // Cloud drives are drives too; CloudDrives only ever does anything for
    // someone who added one.
    auto cloud = CloudDrives::instance();
    connect(cloud, &CloudDrives::changed, this, &Drives::changed);
    connect(cloud, &CloudDrives::mounted, this, [this](const QString &udi, const QString &folder) {
        m_dirty = true;
        Q_EMIT changed();
        Q_EMIT mounted(udi, folder);
    });
    connect(cloud, &CloudDrives::failed, this, &Drives::failed);
    // Drives mapped before they became folders, or whose NAS was off when
    // the PC came online, connect once Files is running.
    QTimer::singleShot(2000, this, &Drives::adoptShares);
}

void Drives::watch(const QString &udi)
{
    Solid::Device device(udi);
    auto access = device.as<Solid::StorageAccess>();
    if (!access) {
        return;
    }
    connect(access, &Solid::StorageAccess::accessibilityChanged, this, &Drives::changed, Qt::UniqueConnection);
}

QList<Drive> Drives::list() const
{
    // Asking udisks is a D-Bus round trip per device, and titles and
    // breadcrumbs ask often; the answer only changes when a device does.
    if (m_dirty) {
        m_cache = scan();
        m_dirty = false;
    }
    return m_cache;
}

QList<Drive> Drives::scan() const
{
    QList<Drive> drives;

    Drive system;
    system.name = QStringLiteral("Loomra OS");
    system.chip = rootEncrypted() || qEnvironmentVariableIsSet("WILDOS_FILES_RIG_ENCRYPTED") ? QCoreApplication::translate("Drives", "Encrypted") : QString();
    system.themeIcon = QStringLiteral("drive-harddisk");
    system.lineIcon = QStringLiteral("drive");
    system.mountPath = QStringLiteral("/");
    system.mounted = true;
    system.system = true;
    const QStorageInfo root(QStringLiteral("/"));
    system.total = root.bytesTotal();
    system.free = root.bytesAvailable();
    drives.append(system);

    const auto devices = Solid::Device::listFromType(Solid::DeviceInterface::StorageAccess);
    for (const Solid::Device &device : devices) {
        auto access = device.as<Solid::StorageAccess>();
        auto volume = device.as<Solid::StorageVolume>();
        auto block = device.as<Solid::Block>();
        // Not Solid's StorageAccess::isIgnored(): it says yes to every
        // volume that isn't mounted, which hid a USB stick allowed through
        // USBGuard until something mounted it, and to every mount outside
        // /media, which hid drives Disks mounts under /mnt (#150). Hidden
        // volumes are caught by StorageVolume::isIgnored() below, and mounts
        // outside the user's paths by userMountPath().
        if (!access) {
            continue;
        }
        const bool removable = removableDevice(device);
        // An encrypted USB stick shows as itself, locked or not: opening it
        // asks for its password, and once open the file system inside is
        // not listed a second time.
        const bool encrypted = volume && volume->usage() == Solid::StorageVolume::Encrypted;
        if (volume && (volume->isIgnored() || (volume->usage() != Solid::StorageVolume::FileSystem && !(encrypted && removable)))) {
            continue;
        }
        if (volume && !encrypted && removableDevice(volume->encryptedContainer())) {
            continue;
        }
        QString image;
        if (block && block->device().startsWith(QStringLiteral("/dev/loop"))) {
            image = imageBehind(device.udi());
            if (image.isEmpty()) {
                continue;
            }
        }
        if (volume && (volume->fsType() == QStringLiteral("swap") || volume->fsType() == QStringLiteral("squashfs"))) {
            continue;
        }
        const bool ntfs = volume && isNtfs(volume->fsType());
        const QString path = access->filePath();
        if (access->isAccessible() && !userMountPath(path + QLatin1Char('/'))) {
            continue;
        }

        Drive drive;
        drive.udi = device.udi();
        drive.mounted = access->isAccessible();
        drive.mountPath = drive.mounted ? path : QString();

        const bool optical = device.is<Solid::OpticalDisc>();
        const auto share = device.as<Solid::NetworkShare>();
        drive.removable = removable || optical;
        // Windows keeps its recovery tools on a small NTFS partition it
        // never shows; neither does Files.
        if (ntfs && !drive.removable && volume && volume->size() < 2000000000ULL) {
            continue;
        }
        const bool windowsSystem = ntfs && drive.mounted && QFileInfo::exists(drive.mountPath + QStringLiteral("/Windows/System32"));
        drive.chip = encrypted ? QCoreApplication::translate("Drives", "Encrypted")
            : share ? QCoreApplication::translate("Drives", "Network")
            : drive.removable ? QCoreApplication::translate("Drives", "Removable")
            : ntfs ? QStringLiteral("Windows") : QString();
        QString label = volume ? volume->label().trimmed() : QString();
        if (encrypted && label.isEmpty()) {
            for (const Solid::Device &inner : devices) {
                auto innerVolume = inner.as<Solid::StorageVolume>();
                if (innerVolume && innerVolume->encryptedContainer().udi() == device.udi()) {
                    label = innerVolume->label().trimmed();
                    break;
                }
            }
        }
        drive.total = volume ? qint64(volume->size()) : 0;
        if (drive.mounted) {
            const QStorageInfo info(drive.mountPath);
            drive.free = info.bytesAvailable();
            if (info.bytesTotal() > 0) {
                drive.total = info.bytesTotal();
            }
        }
        if (windowsSystem) {
            drive.name = QStringLiteral("Windows (C:)");
        } else if (!label.isEmpty()) {
            drive.name = label;
        } else if (share) {
            drive.name = shareName(share->url(), path);
        } else if (!image.isEmpty()) {
            drive.name = QFileInfo(image).completeBaseName();
        } else if (optical) {
            drive.name = QCoreApplication::translate("Drives", "Disc");
        } else if (drive.removable) {
            drive.name = QCoreApplication::translate("Drives", "USB drive");
        } else {
            drive.name = sizeName(volume ? qint64(volume->size()) : drive.total);
        }
        if (!image.isEmpty()) {
            drive.removable = true;
            drive.chip = QCoreApplication::translate("Drives", "Disc image");
        }
        static const bool networkIcon = QIcon::hasThemeIcon(QStringLiteral("network-server"));
        drive.themeIcon = optical || !image.isEmpty() ? QStringLiteral("media-optical")
            : drive.removable ? QStringLiteral("drive-removable-media-usb")
            : share && networkIcon ? QStringLiteral("network-server")
            : QStringLiteral("drive-harddisk");
        drive.lineIcon = drive.removable ? QStringLiteral("usb") : share ? QStringLiteral("server") : QStringLiteral("drive");
        drives.append(drive);
    }

    // Network drives the person mapped, after the drives in the PC, as
    // File Explorer lists them.
    const QSet<QString> smb = smbMounts();
    for (const QUrl &url : networkDrives()) {
        Drive drive;
        drive.udi = networkUdi(url);
        drive.url = url;
        drive.mounted = true;
        if (isFolderShare(url)) {
            drive.folder = shareFolder(url);
            drive.mounted = smb.contains(drive.folder);
            drive.mountPath = drive.mounted ? drive.folder : QString();
        }
        drive.name = shareName(url, QString());
        drive.chip = QCoreApplication::translate("Drives", "Network");
        static const bool networkIcon = QIcon::hasThemeIcon(QStringLiteral("network-server"));
        drive.themeIcon = networkIcon ? QStringLiteral("network-server") : QStringLiteral("drive-harddisk");
        drive.lineIcon = QStringLiteral("server");
        drives.append(drive);
    }

    // Cloud drives, by the name File Explorer gives them ("OneDrive -
    // Personal"). Their free space is never asked for: that is a question
    // to the cloud, and would hold up Files while offline.
    auto cloud = CloudDrives::instance();
    for (const CloudDrive &account : cloud->list()) {
        Drive drive;
        drive.udi = CloudDrives::udi(account.remote);
        drive.kind = QStringLiteral("cloud");
        drive.name = account.name;
        drive.folder = account.folder;
        drive.mounted = cloud->isMounted(account);
        drive.mountPath = drive.mounted ? drive.folder : QString();
        drive.chip = QCoreApplication::translate("Drives", "Cloud");
        // The theme's own folder for the service when it has one, else a
        // plain cloud folder.
        const QString own = account.kind == QLatin1String("onedrive") ? QStringLiteral("folder-onedrive")
            : account.kind == QLatin1String("dropbox") ? QStringLiteral("folder-dropbox")
            : account.kind == QLatin1String("drive") ? QStringLiteral("folder-gdrive")
            : QString();
        drive.themeIcon = !own.isEmpty() && QIcon::hasThemeIcon(own) ? own : QStringLiteral("folder-cloud");
        drive.lineIcon = QStringLiteral("cloud");
        drives.append(drive);
    }

    // Phones and tablets plugged in by USB, under This computer as File
    // Explorer lists them, opened through KIO (kio-extras' mtp:/ for
    // Android, afc:/ for an iPhone). An Android phone only offers its files
    // once "File transfer" is chosen on it.
    const auto players = Solid::Device::listFromType(Solid::DeviceInterface::PortableMediaPlayer);
    for (const Solid::Device &device : players) {
        auto player = device.as<Solid::PortableMediaPlayer>();
        const QStringList protocols = player ? player->supportedProtocols() : QStringList();
        QUrl url;
        if (protocols.contains(QLatin1String("mtp")) && KProtocolInfo::isKnownProtocol(QStringLiteral("mtp"))) {
            url = QUrl(QStringLiteral("mtp:udi=") + device.udi());
        } else if (protocols.contains(QLatin1String("afc")) && KProtocolInfo::isKnownProtocol(QStringLiteral("afc"))) {
            url.setScheme(QStringLiteral("afc"));
            url.setHost(device.udi().section(QLatin1Char('/'), -1));
            url.setPath(QStringLiteral("/"));
        } else {
            continue;
        }
        Drive drive;
        drive.udi = device.udi();
        drive.kind = QStringLiteral("phone");
        drive.url = url;
        drive.mounted = true;
        // udev falls back to the USB ids when a device gives no name.
        static const QRegularExpression usbId(QStringLiteral("^[0-9a-fA-F]{4}$"));
        QString product = device.product().trimmed().replace(QLatin1Char('_'), QLatin1Char(' '));
        QString vendor = device.vendor().trimmed().replace(QLatin1Char('_'), QLatin1Char(' '));
        product = usbId.match(product).hasMatch() ? QString() : product;
        vendor = usbId.match(vendor).hasMatch() ? QString() : vendor;
        drive.name = !product.isEmpty() ? product : !vendor.isEmpty() ? vendor : QCoreApplication::translate("Drives", "Portable device");
        static const bool phoneIcon = QIcon::hasThemeIcon(QStringLiteral("smartphone"));
        drive.themeIcon = phoneIcon ? QStringLiteral("smartphone") : QStringLiteral("phone");
        drive.lineIcon = QStringLiteral("phone");
        drives.append(drive);
    }

    for (const DriveFormat::Blank &blank : DriveFormat::blankDrives()) {
        Drive drive;
        drive.udi = blank.udi;
        drive.blank = true;
        drive.removable = true;
        drive.total = blank.size;
        drive.name = blank.kind.left(1).toUpper() + blank.kind.mid(1) + QCoreApplication::translate("Drives", " (needs formatting)");
        drive.chip = QCoreApplication::translate("Drives", "Removable");
        drive.themeIcon = QStringLiteral("drive-removable-media-usb");
        drive.lineIcon = QStringLiteral("usb");
        drives.append(drive);
    }

    // The design rig has no udisks to report a Windows partition or a USB
    // stick: WILDOS_FILES_RIG_DRIVES="name|chip|removable|total|free|path;..."
    // adds drives as the code above would have named them.
    const QStringList fakes = qEnvironmentVariable("WILDOS_FILES_RIG_DRIVES").split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &fake : fakes) {
        const QStringList f = fake.split(QLatin1Char('|'));
        if (f.size() < 6) {
            continue;
        }
        Drive drive;
        drive.name = f[0];
        drive.chip = f[1];
        drive.removable = f[2] == QLatin1String("1");
        drive.total = f[3].toLongLong();
        drive.free = f[4].toLongLong();
        drive.mountPath = f[5];
        drive.mounted = true;
        drive.udi = QStringLiteral("/rig/") + drive.name;
        drive.themeIcon = drive.removable ? QStringLiteral("drive-removable-media-usb") : QStringLiteral("drive-harddisk");
        drive.lineIcon = drive.removable ? QStringLiteral("usb") : QStringLiteral("drive");
        drives.append(drive);
    }
    return drives;
}

QList<QUrl> Drives::networkDrives() const
{
    const KConfigGroup group = KSharedConfig::openConfig(QStringLiteral("wildosfilesrc"))->group(QLatin1String(networkGroup));
    QList<QUrl> urls;
    for (const QString &text : group.readEntry(networkKey, QStringList())) {
        const QUrl url(text);
        if (url.isValid() && !url.host().isEmpty() && !urls.contains(url)) {
            urls.append(url);
        }
    }
    return urls;
}

void Drives::saveNetworkDrives(const QList<QUrl> &urls)
{
    QStringList texts;
    for (const QUrl &u : urls) {
        texts << u.toString();
    }
    KConfigGroup group = KSharedConfig::openConfig(QStringLiteral("wildosfilesrc"))->group(QLatin1String(networkGroup));
    group.writeEntry(networkKey, texts);
    group.sync();
}

void Drives::forgetNetworkDrive(const QUrl &url)
{
    QList<QUrl> urls = networkDrives();
    urls.removeAll(url);
    saveNetworkDrives(urls);
    KConfigGroup folders = KSharedConfig::openConfig(QStringLiteral("wildosfilesrc"))->group(QLatin1String(foldersGroup));
    folders.deleteEntry(folderKey(url));
    folders.sync();
    m_dirty = true;
    Q_EMIT changed();
}

QString Drives::networkUdi(const QUrl &url)
{
    return QStringLiteral("network:") + url.toString();
}

QVariantMap Drives::checkNetworkAddress(const QString &text)
{
    QString address = text.trimmed();
    QUrl url;
    if (address.contains(QLatin1String("://"))) {
        url = QUrl(address);
    } else {
        // \\nas\Media as Windows writes it, //nas/Media, or nas/Media.
        address.replace(QLatin1Char('\\'), QLatin1Char('/'));
        while (address.startsWith(QLatin1Char('/'))) {
            address.remove(0, 1);
        }
        url = QUrl(QStringLiteral("smb://") + address);
    }
    static const QStringList schemes{QStringLiteral("smb"), QStringLiteral("sftp"), QStringLiteral("webdav"), QStringLiteral("webdavs"),
                                     QStringLiteral("ftp")};
    QVariantMap result{{QStringLiteral("ok"), false}};
    if (address.isEmpty()) {
        return result;
    }
    if (!url.isValid() || url.host().isEmpty() || !schemes.contains(url.scheme())) {
        result.insert(QStringLiteral("message"),
                      QCoreApplication::translate("Drives", "Type the address as \\\\computer\\folder, such as \\\\nas\\Media"));
        return result;
    }
    while (url.path().endsWith(QLatin1Char('/')) && url.path().size() > 1) {
        url.setPath(url.path().chopped(1));
    }
    // A computer on its own (\\nas) is no drive on Windows either: only a
    // shared folder on it becomes a real folder other apps can open.
    // Without one, Files could only list the computer's shares itself and
    // every other app would see nothing (#207).
    if (url.scheme() == QLatin1String("smb") && sharePath(url).isEmpty()) {
        result.insert(QStringLiteral("message"),
                      QCoreApplication::translate("Drives", "Add the name of the shared folder too, such as \\\\%1\\Media").arg(url.host()));
        return result;
    }
    result.insert(QStringLiteral("ok"), true);
    result.insert(QStringLiteral("url"), url);
    result.insert(QStringLiteral("name"), shareName(url, QString()));
    return result;
}

QUrl Drives::mapNetworkDrive(const QString &text)
{
    const QVariantMap check = checkNetworkAddress(text);
    if (!check.value(QStringLiteral("ok")).toBool()) {
        return QUrl();
    }
    QUrl url = check.value(QStringLiteral("url")).toUrl();
    for (const QUrl &mapped : networkDrives()) {
        if (sameShare(mapped, url)) {
            url = mapped;
            break;
        }
    }
    // An SMB share is mapped once it is connected, as on Windows, so one
    // that can't be reached is not left behind.
    if (isFolderShare(url)) {
        // Asked for now, so its result is told even if Files was already
        // trying it quietly.
        m_quiet.remove(url);
        connectShare(url);
        return url;
    }
    QList<QUrl> urls = networkDrives();
    if (!urls.contains(url)) {
        urls.append(url);
        saveNetworkDrives(urls);
        Q_EMIT changed();
    }
    return url;
}

void Drives::disconnectNetworkDrive(const QUrl &url)
{
    if (!networkDrives().contains(url)) {
        return;
    }
    if (!isFolderShare(url)) {
        forgetNetworkDrive(url);
        return;
    }
    // Unmounted, and its folder and kept password removed. It leaves the
    // list only once that is done: otherwise the drive would still come
    // back at start-up while Files no longer showed it.
    const QString message = QCoreApplication::translate("Drives", "%1 could not be disconnected. Try again in a moment.").arg(shareText(url));
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, url, message](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        qInfo().noquote() << "Network drive" << shareText(url) << "disconnect exit" << code << QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (status == QProcess::NormalExit && code == 0) {
            forgetNetworkDrive(url);
            return;
        }
        m_dirty = true;
        Q_EMIT changed();
        // 126 is the password prompt being cancelled.
        if (status != QProcess::NormalExit || code != 126) {
            Q_EMIT failed(message);
        }
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, message](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            p->deleteLater();
            Q_EMIT failed(message);
        }
    });
    p->start(QStringLiteral("pkexec"), {shareHelper, QStringLiteral("disconnect")});
    p->write(QJsonDocument(QJsonObject{{QStringLiteral("server"), url.host()}, {QStringLiteral("share"), sharePath(url)}}).toJson(QJsonDocument::Compact));
    p->closeWriteChannel();
}

Drive Drives::driveFor(const QString &path) const
{
    Drive best;
    qsizetype bestLength = -1;
    const auto all = list();
    for (const Drive &drive : all) {
        if (!drive.mounted) {
            continue;
        }
        const QString root = drive.mountPath.endsWith(QLatin1Char('/')) ? drive.mountPath : drive.mountPath + QLatin1Char('/');
        if ((path + QLatin1Char('/')).startsWith(root) && root.size() > bestLength) {
            best = drive;
            bestLength = root.size();
        }
    }
    return best;
}

bool Drives::isFolderShare(const QUrl &url)
{
    static const bool helper = QFileInfo::exists(shareHelper);
    return helper && url.scheme() == QLatin1String("smb") && !url.host().isEmpty() && !sharePath(url).isEmpty()
        && QHostAddress(url.host()).protocol() != QAbstractSocket::IPv6Protocol && !url.host().contains(QLatin1Char(':'));
}

QString Drives::shareFolder(const QUrl &url)
{
    // Where data/network-drive put it, as it said when it connected: a
    // share whose name another drive has gets a folder of its own.
    const KConfigGroup folders = KSharedConfig::openConfig(QStringLiteral("wildosfilesrc"))->group(QLatin1String(foldersGroup));
    const QString kept = folders.readEntry(folderKey(url), QString());
    if (!kept.isEmpty()) {
        return kept;
    }
    // Not connected yet: the name the helper tries first.
    QString home = QFileInfo(QDir::homePath()).canonicalFilePath();
    if (home.isEmpty()) {
        home = QDir::homePath();
    }
    const QString share = sharePath(url).section(QLatin1Char('/'), -1);
    return home + QStringLiteral("/Network/") + share + QStringLiteral(" (") + shareServer(url) + QLatin1Char(')');
}

QString Drives::mappedFolder(const QUrl &url, QString *udi) const
{
    if (url.scheme() != QLatin1String("smb") || url.host().isEmpty()) {
        return QString();
    }
    const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QSet<QString> smb = smbMounts();
    for (const QUrl &mapped : networkDrives()) {
        if (!isFolderShare(mapped) || shareServer(mapped) != shareServer(url)) {
            continue;
        }
        const QStringList share = sharePath(mapped).split(QLatin1Char('/'));
        if (parts.size() < share.size()) {
            continue;
        }
        bool inside = true;
        for (qsizetype i = 0; i < share.size() && inside; ++i) {
            inside = parts.at(i).compare(share.at(i), Qt::CaseInsensitive) == 0;
        }
        if (!inside) {
            continue;
        }
        const QString folder = shareFolder(mapped);
        if (!smb.contains(folder)) {
            if (udi) {
                *udi = networkUdi(mapped);
            }
            return QString();
        }
        const QStringList rest = parts.mid(share.size());
        return rest.isEmpty() ? folder : folder + QLatin1Char('/') + rest.join(QLatin1Char('/'));
    }
    return QString();
}

void Drives::connectShare(const QUrl &url, const QString &user, const QString &password)
{
    if (!isFolderShare(url)) {
        return;
    }
    if (!user.isEmpty()) {
        m_quiet.remove(url);
        runShareHelper(url, user, password, Attempt::Typed);
        return;
    }
    if (m_connecting.contains(url)) {
        return;
    }
    // The details kept with the drive come first, then ones Files was given
    // for the server before, then a guest; only then is the person asked.
    runShareHelper(url, QString(), QString(), Attempt::Kept);
}

void Drives::tryWallet(const QUrl &url)
{
    // A user name and password Files was given for this server before, kept
    // by KIO (and its wallet). Looked up on a thread: the lookup waits for
    // KIO's password server. A quiet attempt only asks an open wallet, so
    // nothing asks for the wallet's password unprompted.
    const bool quiet = m_quiet.contains(url);
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, url] {
        watcher->deleteLater();
        const QStringList login = watcher->result();
        if (login.isEmpty()) {
            runShareHelper(url, QString(), QString(), Attempt::Guest);
        } else {
            runShareHelper(url, login.value(0), login.value(1), Attempt::Wallet);
        }
    });
    watcher->setFuture(QtConcurrent::run([url, quiet] {
        if (quiet) {
            QDBusInterface wallet(QStringLiteral("org.kde.kwalletd6"), QStringLiteral("/modules/kwalletd6"), QStringLiteral("org.kde.KWallet"));
            const QDBusReply<bool> open = wallet.call(QStringLiteral("isOpen"), QStringLiteral("kdewallet"));
            if (!open.isValid() || !open.value()) {
                return QStringList();
            }
        }
        KPasswdServerClient server;
        KIO::AuthInfo info;
        info.url = url;
        info.verifyPath = true;
        if (server.checkAuthInfo(&info, 0, 0) && !info.username.isEmpty()) {
            return QStringList{info.username, info.password};
        }
        return QStringList();
    }));
}

void Drives::runShareHelper(const QUrl &url, const QString &user, const QString &password, Attempt attempt)
{
    m_connecting.insert(url);
    QJsonObject request{{QStringLiteral("server"), url.host()}, {QStringLiteral("share"), sharePath(url)}};
    if (attempt == Attempt::Typed || attempt == Attempt::Wallet) {
        request.insert(QStringLiteral("username"), user);
        request.insert(QStringLiteral("password"), password);
        // Kept for start-up when the person typed them, or asked for this
        // drive and they came from the wallet: without them the drive would
        // not come back until Files was opened. Never from a quiet attempt.
        request.insert(QStringLiteral("remember"), attempt == Attempt::Typed || !m_quiet.contains(url));
    } else {
        request.insert(QStringLiteral("use"), attempt == Attempt::Guest ? QStringLiteral("guest") : QStringLiteral("kept"));
    }
    const bool typed = attempt == Attempt::Typed;
    // The password goes on the helper's input, never its command line.
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, url, user, password, attempt, typed](int code, QProcess::ExitStatus status) {
        p->deleteLater();
        if (status != QProcess::NormalExit) {
            code = 16;
        }
        const QString folder = QJsonDocument::fromJson(p->readAllStandardOutput()).object().value(QStringLiteral("folder")).toString();
        // In the session log, which Report a problem includes: the helper's
        // own reason (never a password) and how Files went on from it.
        qInfo().noquote() << "Network drive" << shareText(url) << "attempt" << int(attempt) << "exit" << code
                          << QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (code == 10 && attempt == Attempt::Kept) {
            tryWallet(url);
            return;
        }
        if (code == 10 && attempt == Attempt::Wallet) {
            runShareHelper(url, QString(), QString(), Attempt::Guest);
            return;
        }
        if (code == 0 && typed) {
            // Files' own views of the server (Network) use them too, for this
            // session; the helper keeps them for start-up.
            (void)QtConcurrent::run([url, user, password] {
                KPasswdServerClient server;
                KIO::AuthInfo info;
                info.url = url;
                info.username = user;
                info.password = password;
                server.addAuthInfo(info, 0);
            });
        }
        shareDone(url, code, folder, typed);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, url, typed](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            p->deleteLater();
            shareDone(url, 16, QString(), typed);
        }
    });
    p->start(QStringLiteral("pkexec"), {shareHelper, QStringLiteral("connect")});
    p->write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    p->closeWriteChannel();
}

void Drives::shareDone(const QUrl &url, int code, const QString &folder, bool typed)
{
    m_connecting.remove(url);
    const bool quiet = m_quiet.contains(url) && !typed;
    m_quiet.remove(url);
    const bool opening = m_opening.contains(url);
    if (code == 0) {
        m_opening.remove(url);
        QList<QUrl> urls = networkDrives();
        if (!std::any_of(urls.cbegin(), urls.cend(), [&url](const QUrl &u) { return sameShare(u, url); })) {
            urls.append(url);
            saveNetworkDrives(urls);
        }
        if (!folder.isEmpty()) {
            KConfigGroup folders = KSharedConfig::openConfig(QStringLiteral("wildosfilesrc"))->group(QLatin1String(foldersGroup));
            folders.writeEntry(folderKey(url), folder);
            folders.sync();
        }
        m_dirty = true;
        Q_EMIT changed();
        if (!quiet) {
            Q_EMIT shareResult(url, QStringLiteral("connected"), QString(), folder);
        }
        if (opening) {
            Q_EMIT mounted(networkUdi(url), folder);
        }
        return;
    }
    // A folder in the way is said even when Files was connecting quietly:
    // the drive cannot come back until the person moves it.
    if (quiet && code != 15) {
        return;
    }
    m_opening.remove(url);
    if (code == 10) {
        Q_EMIT shareResult(url, QStringLiteral("password"),
                           typed ? QCoreApplication::translate("Drives", "The user name or password is not right. Check them and try again.") : QString(),
                           QString());
        return;
    }
    const QString share = shareText(url);
    QString message;
    switch (code) {
    case 11:
        message = QCoreApplication::translate("Drives", "%1 can't be found or isn't answering. Check that it is switched on and on the same network as this PC.").arg(url.host());
        break;
    case 12:
        message = QCoreApplication::translate("Drives", "%1 has no shared folder called %2. Check the name and try again.").arg(url.host(), sharePath(url).section(QLatin1Char('/'), 0, 0));
        break;
    case 13:
        message = QCoreApplication::translate("Drives", "%1 only shares files over SMB1, an old way that is no longer safe, so Loomra OS doesn't use it. Turn on SMB2 or SMB3 in its settings, then try again.").arg(url.host());
        break;
    case 14:
        message = QCoreApplication::translate("Drives", "This PC can't connect network drives right now. Restart it and try again.");
        break;
    case 15:
        message = QCoreApplication::translate("Drives", "A folder called \"%1\" is already in your Network folder. Move or rename it, then try again.")
                      .arg(QFileInfo(folder.isEmpty() ? shareFolder(url) : folder).fileName());
        break;
    case 126:
        // Cancelled at the password prompt.
        break;
    default:
        message = QCoreApplication::translate("Drives", "%1 could not be connected. Try again in a moment.").arg(share);
        break;
    }
    if (quiet) {
        Q_EMIT failed(message);
        return;
    }
    Q_EMIT shareResult(url, QStringLiteral("failed"), message, QString());
    if (opening && !typed && !message.isEmpty()) {
        Q_EMIT failed(message);
    }
}

void Drives::adoptShares()
{
    const QSet<QString> smb = smbMounts();
    QList<QUrl> waiting;
    for (const QUrl &url : networkDrives()) {
        if (isFolderShare(url) && !smb.contains(shareFolder(url))) {
            waiting << url;
        }
    }
    if (waiting.isEmpty()) {
        return;
    }
    // Only where connecting needs no password from the person, so opening
    // Files never brings up a prompt by itself.
    auto *check = new QProcess(this);
    connect(check, &QProcess::finished, this, [this, check, waiting](int code, QProcess::ExitStatus status) {
        check->deleteLater();
        if (status != QProcess::NormalExit || code != 0) {
            qInfo() << "Network drives not connected at start: connecting would ask for a password, exit" << code;
            return;
        }
        for (const QUrl &url : waiting) {
            m_quiet.insert(url);
            connectShare(url);
        }
    });
    connect(check, &QProcess::errorOccurred, check, &QObject::deleteLater);
    check->start(QStringLiteral("pkcheck"), {QStringLiteral("--action-id"), QStringLiteral("org.wildos.files.network-drive"), QStringLiteral("--process"),
                                             QString::number(QCoreApplication::applicationPid())});
}

void Drives::mount(const QString &udi)
{
    if (udi.startsWith(QLatin1String("cloud:"))) {
        CloudDrives::instance()->connectDrive(udi.mid(6));
        return;
    }
    if (udi.startsWith(QLatin1String("network:"))) {
        const QUrl url(udi.mid(8));
        if (!isFolderShare(url)) {
            return;
        }
        const QString folder = shareFolder(url);
        if (smbMounts().contains(folder)) {
            Q_EMIT mounted(udi, folder);
            return;
        }
        m_opening.insert(url);
        m_quiet.remove(url);
        if (m_connecting.contains(url)) {
            return;
        }
        connectShare(url);
        return;
    }
    for (const Drive &drive : list()) {
        if (drive.udi == udi && drive.blank) {
            Q_EMIT needsFormat(udi, drive.name);
            return;
        }
    }
    Solid::Device device(udi);
    auto access = device.as<Solid::StorageAccess>();
    if (!access) {
        return;
    }
    if (access->isAccessible()) {
        Q_EMIT mounted(udi, access->filePath());
        return;
    }
    connect(access, &Solid::StorageAccess::setupDone, this, [this, udi](Solid::ErrorType error, const QVariant &, const QString &) {
        Solid::Device device(udi);
        auto access = device.as<Solid::StorageAccess>();
        if (error == Solid::NoError && access) {
            Q_EMIT mounted(udi, access->filePath());
        } else if (error != Solid::UserCanceled) {
            Q_EMIT failed(QCoreApplication::translate("Drives", "This drive could not be opened. Check that it is plugged in properly and try again."));
        }
    }, Qt::SingleShotConnection);
    access->setup();
}

bool Drives::isDiscImage(const QString &path)
{
    const QMimeType type = QMimeDatabase().mimeTypeForFile(path);
    return type.inherits(QStringLiteral("application/x-cd-image")) && !type.inherits(QStringLiteral("application/x-iso9660-appimage"))
        && !type.inherits(QStringLiteral("application/vnd.appimage"));
}

// Attached read only through UDisks, which lets the person at the PC do so
// without a password, then mounted like any drive. Opening an image that is
// already attached opens its drive.
void Drives::mountImage(const QString &path)
{
    for (const Solid::Device &device : Solid::Device::listFromType(Solid::DeviceInterface::StorageAccess)) {
        auto block = device.as<Solid::Block>();
        if (block && block->device().startsWith(QStringLiteral("/dev/loop")) && imageBehind(device.udi()) == path) {
            mountImageBlock(path, device.udi(), 0);
            return;
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        Q_EMIT failed(QCoreApplication::translate("Drives", "This disc image could not be opened. Check that you can read it, then try again."));
        return;
    }
    QDBusMessage setup = QDBusMessage::createMethodCall(udisks, QStringLiteral("/org/freedesktop/UDisks2/Manager"), QStringLiteral("org.freedesktop.UDisks2.Manager"),
                                                        QStringLiteral("LoopSetup"));
    setup << QVariant::fromValue(QDBusUnixFileDescriptor(file.handle())) << QVariantMap{{QStringLiteral("read-only"), true}};
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(setup, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, path](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (!reply.isValid()) {
            if (reply.error().name() != QLatin1String("org.freedesktop.UDisks2.Error.NotAuthorizedDismissed")) {
                Q_EMIT failed(QCoreApplication::translate("Drives", "This disc image could not be opened. It may be damaged, or not a kind of disc image Loomra OS can read."));
            }
            return;
        }
        mountImageBlock(path, reply.value().path(), 0);
    });
}

void Drives::mountImageBlock(const QString &path, const QString &block, int tries)
{
    const QString token = imageUdi(path);
    // UDisks looks at what is on the image a moment after attaching it;
    // until then it has no file system to mount.
    const QStringList points = [&] {
        QStringList out;
        const QVariant value = udisksProperty(block, filesystemIface, QStringLiteral("MountPoints"));
        const QDBusArgument arg = value.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            arg.beginArray();
            while (!arg.atEnd()) {
                QByteArray point;
                arg >> point;
                while (point.endsWith('\0')) {
                    point.chop(1);
                }
                out << QString::fromLocal8Bit(point);
            }
            arg.endArray();
        }
        return out;
    }();
    if (!points.isEmpty()) {
        m_dirty = true;
        Q_EMIT changed();
        Q_EMIT mounted(token, points.constFirst());
        return;
    }
    if (!udisksProperty(block, filesystemIface, QStringLiteral("MountPoints")).isValid()) {
        if (tries < 20) {
            QTimer::singleShot(150, this, [this, path, block, tries]() {
                mountImageBlock(path, block, tries + 1);
            });
        } else {
            QDBusMessage remove = QDBusMessage::createMethodCall(udisks, block, loopIface, QStringLiteral("Delete"));
            remove << QVariantMap();
            QDBusConnection::systemBus().asyncCall(remove);
            Q_EMIT failed(QCoreApplication::translate("Drives", "This disc image could not be opened. It may be damaged, or not a kind of disc image Loomra OS can read."));
        }
        return;
    }
    QDBusMessage mount = QDBusMessage::createMethodCall(udisks, block, filesystemIface, QStringLiteral("Mount"));
    mount << QVariantMap();
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(mount, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, token, block](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        const QDBusPendingReply<QString> reply = *watcher;
        if (reply.isValid()) {
            // Gone by itself once it is no longer mounted, so ejecting the
            // drive is all it takes, as on Windows. Only now: set while
            // nothing held it open, the kernel let it go at once.
            QDBusMessage clear = QDBusMessage::createMethodCall(udisks, block, loopIface, QStringLiteral("SetAutoclear"));
            clear << true << QVariantMap();
            QDBusConnection::systemBus().asyncCall(clear);
        }
        if (!reply.isValid()) {
            Q_EMIT failed(QCoreApplication::translate("Drives", "This disc image could not be opened. It may be damaged, or not a kind of disc image Loomra OS can read."));
            return;
        }
        m_dirty = true;
        Q_EMIT changed();
        Q_EMIT mounted(token, reply.value());
    });
}

void Drives::eject(const QString &udi)
{
    Solid::Device device(udi);
    if (auto optical = device.as<Solid::OpticalDrive>()) {
        optical->eject();
        return;
    }
    auto access = device.as<Solid::StorageAccess>();
    if (!access) {
        return;
    }
    connect(access, &Solid::StorageAccess::teardownDone, this, [this](Solid::ErrorType error, const QVariant &, const QString &) {
        if (error != Solid::NoError && error != Solid::UserCanceled) {
            Q_EMIT failed(QCoreApplication::translate("Drives", "This drive is still in use. Close any files or apps using it, then try again."));
        }
        Q_EMIT changed();
    }, Qt::SingleShotConnection);
    access->teardown();
}
