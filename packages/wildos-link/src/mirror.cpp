#include "mirror.h"

#include "packet.h"
#include "service.h"
#include "store.h"
#include "syncthing.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrlQuery>

namespace
{
const QString ErrorPrefix = QStringLiteral("org.wildos.Link.Error.");
const QString FirewallConfig = QStringLiteral("/etc/wildos/firewall.json");
const QString NetworkManager = QStringLiteral("org.freedesktop.NetworkManager");
const QString NetworkManagerPath = QStringLiteral("/org/freedesktop/NetworkManager");

// The port mirrored folders use between devices: beside the link's own
// (TCP 1716 and 1717, UDP 1718) rather than Syncthing's usual 22000, so a
// Syncthing the person runs themselves keeps that one. The firewall opens
// it on Home networks only (settings-firewall).
constexpr quint16 MirrorPort = 1719;

// Lock files, half-finished downloads and caches stay on each device; a
// .stignore the person already has is left alone. (?d) lets a folder that
// holds only these be deleted when it is deleted on another device.
const char DefaultIgnores[] =
    "// Mirrored folders keeps these on each device and never sends them.\n"
    "(?d).~lock.*#\n"
    "(?d)~$*\n"
    "(?d)*.part\n"
    "(?d)*.crdownload\n"
    "(?d)*.kate-swp\n"
    "(?d).*.swp\n"
    "(?d)*~\n"
    "(?d).directory\n"
    "(?d).DS_Store\n"
    "(?d)._*\n"
    "(?d)Thumbs.db\n"
    "(?d)desktop.ini\n"
    "(?d).Trash-*\n"
    "(?d).cache\n";

// Syncthing's name for a conflict copy: the original name with
// .sync-conflict-<date>-<time>-<short device id> before its extension.
const QRegularExpression ConflictName(QStringLiteral("^(.*)\\.sync-conflict-\\d{8}-\\d{6}-([A-Z2-7]{7})(\\.[^./]*)?$"));

QString engineType(const QString &mode)
{
    if (mode == QLatin1String("send")) {
        return QStringLiteral("sendonly");
    }
    if (mode == QLatin1String("receive")) {
        return QStringLiteral("receiveonly");
    }
    return QStringLiteral("sendreceive");
}

// What a folder is on the other device: one sending only is one receiving
// only there.
QString otherSide(const QString &mode)
{
    if (mode == QLatin1String("send")) {
        return QStringLiteral("receive");
    }
    if (mode == QLatin1String("receive")) {
        return QStringLiteral("send");
    }
    return QStringLiteral("both");
}

QString shortId(const QString &syncthingId)
{
    return syncthingId.left(7);
}

QString engineAddress(const QString &address, quint16 port)
{
    QHostAddress host(address);
    if (host.isNull() || port == 0) {
        return QStringLiteral("dynamic");
    }
    bool v4 = false;
    const quint32 plain = host.toIPv4Address(&v4);
    if (v4) {
        return QStringLiteral("tcp://%1:%2").arg(QHostAddress(plain).toString()).arg(port);
    }
    return QStringLiteral("tcp://[%1]:%2").arg(host.toString()).arg(port);
}

QString newFolderId()
{
    QString id = QStringLiteral("mirror-");
    for (int i = 0; i < 12; ++i) {
        id.append(QLatin1Char("abcdefghijklmnopqrstuvwxyz0123456789"[QRandomGenerator::system()->bounded(36)]));
    }
    return id;
}

// A path a linked device asks for, relative to home: no way out of home,
// nothing hidden (~/.ssh, ~/.config) and not ~/bin, which is on PATH.
bool safeRelative(const QString &relative)
{
    const QString clean = QDir::cleanPath(relative);
    if (clean.isEmpty() || clean == QLatin1String(".") || QDir::isAbsolutePath(clean)) {
        return false;
    }
    const QStringList parts = clean.split(QLatin1Char('/'));
    if (parts.first() == QLatin1String("bin")) {
        return false;
    }
    for (const QString &part : parts) {
        if (part.isEmpty() || part.startsWith(QLatin1Char('.'))) {
            return false;
        }
    }
    return true;
}

QVariant systemProperty(const QString &path, const QString &interface, const QString &name)
{
    QDBusMessage call = QDBusMessage::createMethodCall(NetworkManager, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    call << interface << name;
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 3000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    return reply.arguments().first().value<QDBusVariant>().variant();
}

// On a network the person marked Home in Settings > Network (the firewall
// keeps the marks), VPNs aside: a VPN is not the network this PC is on.
bool onHomeNetwork()
{
    QFile file(FirewallConfig);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonObject networks = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("networks")).toObject();
    if (networks.isEmpty()) {
        return false;
    }
    const QVariant active = systemProperty(NetworkManagerPath, NetworkManager, QStringLiteral("ActiveConnections"));
    QList<QDBusObjectPath> paths;
    if (active.canConvert<QDBusArgument>()) {
        active.value<QDBusArgument>() >> paths;
    } else {
        paths = active.value<QList<QDBusObjectPath>>();
    }
    const QString activeInterface = NetworkManager + QStringLiteral(".Connection.Active");
    for (const QDBusObjectPath &path : paths) {
        if (systemProperty(path.path(), activeInterface, QStringLiteral("Vpn")).toBool()) {
            continue;
        }
        const QString uuid = systemProperty(path.path(), activeInterface, QStringLiteral("Uuid")).toString();
        if (networks.value(uuid).toString() == QLatin1String("home")) {
            return true;
        }
    }
    return false;
}
}

Mirror::Paths Mirror::defaultPaths()
{
    Paths paths;
    paths.home = QDir::homePath();
    paths.state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/wildos-mirror");
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    paths.socket = (runtime.isEmpty() ? paths.state : runtime) + QStringLiteral("/wildos-mirror.sock");
    paths.port = MirrorPort;
    return paths;
}

Mirror::Mirror(Service *service, const Paths &paths, bool onBus)
    : QObject(service)
    , m_service(service)
    , m_paths(paths)
    , m_engine(new Syncthing(paths.state + QStringLiteral("/engine"), paths.socket, paths.port, this))
    , m_trustCheck(onHomeNetwork)
    , m_statusTimer(new QTimer(this))
    , m_reconcileTimer(new QTimer(this))
    , m_networkTimer(new QTimer(this))
{
    m_statusTimer->setSingleShot(true);
    m_statusTimer->setInterval(700);
    connect(m_statusTimer, &QTimer::timeout, this, &Mirror::refreshStatus);
    m_reconcileTimer->setSingleShot(true);
    m_reconcileTimer->setInterval(300);
    connect(m_reconcileTimer, &QTimer::timeout, this, &Mirror::reconcile);
    // NetworkManager says several things in a row when a network comes up.
    m_networkTimer->setSingleShot(true);
    m_networkTimer->setInterval(1000);
    connect(m_networkTimer, &QTimer::timeout, this, &Mirror::networkChanged);

    connect(service, &Service::PacketReceived, this, [this](const QString &type, const QString &id, const QString &body) {
        onPacket(type, id, body);
    });
    connect(service, &Service::PresenceChanged, this, [this](const QString &id, const QString &presence) {
        if (presence == QLatin1String("near")) {
            onNear(id);
        }
        announce();
    });
    connect(service, &Service::DeviceRemoved, this, &Mirror::forgetDevice);
    connect(m_engine, &Syncthing::ready, this, [this] {
        m_reconcileTimer->start(0);
        for (const Folder &folder : std::as_const(m_folders)) {
            walkForConflicts(folder.id);
        }
        announce();
    });
    connect(m_engine, &Syncthing::stopped, this, &Mirror::announce);
    connect(m_engine, &Syncthing::event, this, &Mirror::onEvent);

    load();
    m_trusted = m_trustCheck();

    if (onBus) {
        QDBusConnection::systemBus().connect(NetworkManager, NetworkManagerPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                             QStringLiteral("PropertiesChanged"), this, SLOT(onNetworkSignal()));
        m_watcher = new QFileSystemWatcher(this);
        m_watcher->addPath(QFileInfo(FirewallConfig).absolutePath());
        if (QFile::exists(FirewallConfig)) {
            m_watcher->addPath(FirewallConfig);
        }
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &Mirror::onNetworkSignal);
        connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &Mirror::onNetworkSignal);
        QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/wildos/Link/Mirror"), this,
                                                     QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    }
    updateEngine();
}

Mirror::~Mirror() = default;

void Mirror::setTrustCheck(std::function<bool()> check)
{
    m_trustCheck = std::move(check);
    networkChanged();
}

void Mirror::onNetworkSignal()
{
    // The firewall writes its config by replacing it, which drops the
    // watch on the file itself.
    if (m_watcher && QFile::exists(FirewallConfig) && !m_watcher->files().contains(FirewallConfig)) {
        m_watcher->addPath(FirewallConfig);
    }
    m_networkTimer->start();
}

void Mirror::networkChanged()
{
    const bool now = m_trustCheck ? m_trustCheck() : true;
    if (now == m_trusted) {
        return;
    }
    m_trusted = now;
    m_reconcileTimer->start();
    announce();
}

QString Mirror::error(const QString &name, const QString &message)
{
    if (calledFromDBus()) {
        sendErrorReply(ErrorPrefix + name, message);
    } else {
        qWarning("wildos-link: mirror: %s", qPrintable(message));
    }
    return {};
}

void Mirror::load()
{
    QFile file(m_paths.state + QStringLiteral("/mirror.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue &value : root.value(QStringLiteral("folders")).toArray()) {
        const QJsonObject o = value.toObject();
        Folder folder;
        folder.id = o.value(QStringLiteral("id")).toString();
        folder.path = o.value(QStringLiteral("path")).toString();
        folder.mode = o.value(QStringLiteral("mode")).toString();
        folder.trustedOnly = o.value(QStringLiteral("trustedOnly")).toBool(true);
        for (const QJsonValue &device : o.value(QStringLiteral("devices")).toArray()) {
            folder.devices.append(device.toString());
        }
        if (!folder.id.isEmpty() && !folder.path.isEmpty()) {
            m_folders.insert(folder.id, folder);
        }
    }
    const QJsonObject peers = root.value(QStringLiteral("peers")).toObject();
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        m_peers.insert(it.key(), {o.value(QStringLiteral("syncthing")).toString(), quint16(o.value(QStringLiteral("port")).toInt())});
    }
    for (const QJsonValue &value : root.value(QStringLiteral("conflicts")).toArray()) {
        const QJsonObject o = value.toObject();
        m_conflicts.append({o.value(QStringLiteral("folder")).toString(), o.value(QStringLiteral("original")).toString(),
                            o.value(QStringLiteral("copy")).toString(), o.value(QStringLiteral("device")).toString()});
    }
    const QJsonObject leaves = root.value(QStringLiteral("leaves")).toObject();
    for (auto it = leaves.begin(); it != leaves.end(); ++it) {
        QStringList ids;
        for (const QJsonValue &id : it.value().toArray()) {
            ids.append(id.toString());
        }
        m_pendingLeaves.insert(it.key(), ids);
    }
}

void Mirror::save()
{
    QJsonArray folders;
    for (const Folder &folder : std::as_const(m_folders)) {
        folders.append(QJsonObject{{QStringLiteral("id"), folder.id},
                                   {QStringLiteral("path"), folder.path},
                                   {QStringLiteral("mode"), folder.mode},
                                   {QStringLiteral("trustedOnly"), folder.trustedOnly},
                                   {QStringLiteral("devices"), QJsonArray::fromStringList(folder.devices)}});
    }
    QJsonObject peers;
    for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it) {
        peers.insert(it.key(), QJsonObject{{QStringLiteral("syncthing"), it->syncthing}, {QStringLiteral("port"), int(it->port)}});
    }
    QJsonArray conflicts;
    for (const Conflict &c : std::as_const(m_conflicts)) {
        conflicts.append(QJsonObject{{QStringLiteral("folder"), c.folder},
                                     {QStringLiteral("original"), c.original},
                                     {QStringLiteral("copy"), c.copy},
                                     {QStringLiteral("device"), c.device}});
    }
    QJsonObject leaves;
    for (auto it = m_pendingLeaves.cbegin(); it != m_pendingLeaves.cend(); ++it) {
        if (!it->isEmpty()) {
            leaves.insert(it.key(), QJsonArray::fromStringList(*it));
        }
    }
    QDir().mkpath(m_paths.state);
    QFile::setPermissions(m_paths.state, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile file(m_paths.state + QStringLiteral("/mirror.json"));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{{QStringLiteral("folders"), folders},
                                             {QStringLiteral("peers"), peers},
                                             {QStringLiteral("conflicts"), conflicts},
                                             {QStringLiteral("leaves"), leaves}})
                       .toJson());
        file.commit();
    }
}

QString Mirror::deviceName(const QString &deviceId) const
{
    const DeviceRecord *record = m_service->store()->device(deviceId);
    return record ? record->name : QString();
}

QString Mirror::nameForShortId(const QString &id) const
{
    if (id == shortId(m_engine->deviceId())) {
        return m_service->deviceName();
    }
    for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it) {
        if (shortId(it->syncthing) == id) {
            const QString name = deviceName(it.key());
            if (!name.isEmpty()) {
                return name;
            }
        }
    }
    return tr("another device");
}

bool Mirror::reachable(const QString &deviceId) const
{
    return m_service->Device(deviceId).value(QStringLiteral("reachable")).toBool();
}

void Mirror::announce()
{
    if (m_announcePending) {
        return;
    }
    m_announcePending = true;
    QTimer::singleShot(0, this, [this] {
        m_announcePending = false;
        Q_EMIT Changed();
    });
}

void Mirror::sendHello(const QString &deviceId, bool answer)
{
    if (m_engine->deviceId().isEmpty() && !m_engine->prepare()) {
        return;
    }
    m_service->sendPacket(deviceId, Packet::make(QStringLiteral("wildos.sync.hello"),
                                                 {{QStringLiteral("syncthing"), m_engine->deviceId()},
                                                  {QStringLiteral("port"), int(m_paths.port)},
                                                  {QStringLiteral("answer"), answer}}));
}

// Only PCs that can mirror answer. Loomra OS Mobile has the sync feature
// name but no engine yet, so it never says hello and is never offered.
void Mirror::onNear(const QString &deviceId)
{
    const DeviceRecord *record = m_service->store()->device(deviceId);
    if (record && Syncthing::installed()) {
        sendHello(deviceId, false);
    }
}

void Mirror::invite(const Folder &folder, const QString &deviceId)
{
    const QString relative = QDir(m_paths.home).relativeFilePath(folder.path);
    QStringList devices = folder.devices;
    devices.append(m_service->store()->deviceId());
    m_service->sendPacket(deviceId, Packet::make(QStringLiteral("wildos.sync.invite"),
                                                 {{QStringLiteral("folder"), folder.id},
                                                  {QStringLiteral("name"), QFileInfo(folder.path).fileName()},
                                                  {QStringLiteral("path"), relative},
                                                  {QStringLiteral("mode"), folder.mode},
                                                  {QStringLiteral("trustedOnly"), folder.trustedOnly},
                                                  {QStringLiteral("devices"), QJsonArray::fromStringList(devices)}}));
}

void Mirror::leave(const QString &folderId, const QString &deviceId)
{
    if (!m_service->sendPacket(deviceId, Packet::make(QStringLiteral("wildos.sync.leave"), {{QStringLiteral("folder"), folderId}}))) {
        // Told the next time it is near.
        QStringList &pending = m_pendingLeaves[deviceId];
        if (!pending.contains(folderId)) {
            pending.append(folderId);
        }
    }
}

void Mirror::onPacket(const QString &type, const QString &deviceId, const QString &body)
{
    if (!type.startsWith(QLatin1String("wildos.sync."))) {
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(body.toUtf8()).object();
    if (type == QLatin1String("wildos.sync.hello")) {
        const QString id = object.value(QStringLiteral("syncthing")).toString();
        const int port = object.value(QStringLiteral("port")).toInt();
        if (id.size() != 63 || port <= 0 || port > 65535) {
            return;
        }
        const bool changed = m_peers.value(deviceId).syncthing != id || m_peers.value(deviceId).port != port;
        m_peers.insert(deviceId, {id, quint16(port)});
        if (!object.value(QStringLiteral("answer")).toBool()) {
            sendHello(deviceId, true);
        }
        const QStringList leaves = m_pendingLeaves.take(deviceId);
        for (const QString &folder : leaves) {
            leave(folder, deviceId);
        }
        for (const Folder &folder : std::as_const(m_folders)) {
            if (folder.devices.contains(deviceId)) {
                invite(folder, deviceId);
            }
        }
        if (changed || !leaves.isEmpty()) {
            save();
        }
        m_reconcileTimer->start();
        announce();
        return;
    }
    if (!m_peers.contains(deviceId)) {
        return;
    }
    const QString folderId = object.value(QStringLiteral("folder")).toString();
    if (type == QLatin1String("wildos.sync.invite")) {
        acceptInvite(deviceId, object);
    } else if (type == QLatin1String("wildos.sync.leave")) {
        auto it = m_folders.find(folderId);
        if (it == m_folders.end()) {
            return;
        }
        it->devices.removeAll(deviceId);
        if (it->devices.isEmpty()) {
            dropFolder(folderId);
        } else {
            save();
            m_reconcileTimer->start();
            announce();
        }
    } else if (type == QLatin1String("wildos.sync.conflict")) {
        if (!m_folders.value(folderId).devices.contains(deviceId)) {
            return;
        }
        const QString original = QDir::cleanPath(object.value(QStringLiteral("original")).toString());
        const QString copy = QDir::cleanPath(object.value(QStringLiteral("copy")).toString());
        if (original.startsWith(QLatin1String("../")) || copy.startsWith(QLatin1String("../")) || QDir::isAbsolutePath(original)
            || QDir::isAbsolutePath(copy)) {
            return;
        }
        recordConflict({folderId, original, copy, object.value(QStringLiteral("device")).toString().left(100)}, false);
    } else if (type == QLatin1String("wildos.sync.resolved")) {
        const QString copy = object.value(QStringLiteral("copy")).toString();
        const qsizetype before = m_conflicts.size();
        m_conflicts.removeIf([&](const Conflict &c) {
            return c.folder == folderId && c.copy == copy;
        });
        if (m_conflicts.size() != before) {
            save();
            announce();
        }
    }
}

// A linked device shares a folder: it goes into the same place under home
// here, merged with whatever is there already. Nothing is asked: the
// devices are linked, and only theirs are ever accepted.
void Mirror::acceptInvite(const QString &deviceId, const QJsonObject &body)
{
    const QString id = body.value(QStringLiteral("folder")).toString();
    const QString relative = body.value(QStringLiteral("path")).toString();
    QString mode = body.value(QStringLiteral("mode")).toString();
    if (!id.startsWith(QLatin1String("mirror-")) || id.size() > 64 || !safeRelative(relative)
        || (mode != QLatin1String("both") && mode != QLatin1String("send") && mode != QLatin1String("receive"))) {
        return;
    }
    mode = otherSide(mode);
    QStringList devices{deviceId};
    const QString self = m_service->store()->deviceId();
    for (const QJsonValue &value : body.value(QStringLiteral("devices")).toArray()) {
        const QString other = value.toString();
        if (other != self && !devices.contains(other) && m_service->store()->device(other)) {
            devices.append(other);
        }
    }

    auto it = m_folders.find(id);
    if (it != m_folders.end()) {
        for (const QString &device : std::as_const(devices)) {
            if (!it->devices.contains(device)) {
                it->devices.append(device);
            }
        }
        it->mode = mode;
    } else {
        const QString path = QDir::cleanPath(m_paths.home + QLatin1Char('/') + relative);
        if (!checkPath(path, QString()).isEmpty()) {
            qWarning("wildos-link: mirror: not taking %s from %s", qPrintable(relative), qPrintable(deviceName(deviceId)));
            return;
        }
        QDir().mkpath(path);
        if (!checkPath(path, QString()).isEmpty()) {
            return;
        }
        QFile ignores(path + QStringLiteral("/.stignore"));
        if (!ignores.exists() && ignores.open(QIODevice::WriteOnly)) {
            ignores.write(DefaultIgnores);
        }
        Folder folder;
        folder.id = id;
        folder.path = QFileInfo(path).canonicalFilePath();
        folder.devices = devices;
        folder.mode = mode;
        folder.trustedOnly = body.value(QStringLiteral("trustedOnly")).toBool(true);
        m_folders.insert(id, folder);
    }
    save();
    updateEngine();
    m_reconcileTimer->start();
    announce();
}

void Mirror::forgetDevice(const QString &deviceId)
{
    m_peers.remove(deviceId);
    m_pendingLeaves.remove(deviceId);
    QStringList empty;
    for (Folder &folder : m_folders) {
        folder.devices.removeAll(deviceId);
        if (folder.devices.isEmpty()) {
            empty.append(folder.id);
        }
    }
    for (const QString &id : std::as_const(empty)) {
        dropFolder(id);
    }
    save();
    m_reconcileTimer->start();
    announce();
}

void Mirror::dropFolder(const QString &id)
{
    m_folders.remove(id);
    m_conflicts.removeIf([&](const Conflict &c) {
        return c.folder == id;
    });
    save();
    // Taken out of the engine's config before it stops, so it is not
    // mirrored again by an old config the next time it runs.
    if (m_engine->running()) {
        reconcile();
    }
    updateEngine();
    announce();
}

// Why a folder cannot be mirrored, or empty.
QString Mirror::checkPath(const QString &path, const QString &except) const
{
    const QString home = QFileInfo(m_paths.home).canonicalFilePath();
    const QString real = QFileInfo(path).exists() ? QFileInfo(path).canonicalFilePath() : QDir::cleanPath(path);
    if (real.isEmpty() || !real.startsWith(home + QLatin1Char('/'))) {
        return tr("Choose a folder in your home folder.");
    }
    if (!safeRelative(real.mid(home.size() + 1))) {
        return tr("Hidden folders and system folders can't be mirrored.");
    }
    for (const Folder &folder : m_folders) {
        if (folder.id == except) {
            continue;
        }
        if (folder.path == real || real.startsWith(folder.path + QLatin1Char('/')) || folder.path.startsWith(real + QLatin1Char('/'))) {
            return tr("This folder, or one inside it, is already mirrored.");
        }
    }
    return {};
}

QString Mirror::Folders()
{
    QJsonArray list;
    for (const Folder &folder : std::as_const(m_folders)) {
        list.append(describe(folder));
    }
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

QString Mirror::Devices()
{
    QJsonArray list;
    for (auto it = m_peers.cbegin(); it != m_peers.cend(); ++it) {
        if (const DeviceRecord *record = m_service->store()->device(it.key())) {
            list.append(QJsonObject{{QStringLiteral("id"), record->id},
                                    {QStringLiteral("name"), record->name},
                                    {QStringLiteral("reachable"), reachable(record->id)}});
        }
    }
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

QStringList Mirror::FoldersWith(const QString &deviceId)
{
    QStringList names;
    for (const Folder &folder : std::as_const(m_folders)) {
        if (folder.devices.contains(deviceId)) {
            names.append(QFileInfo(folder.path).fileName());
        }
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

QString Mirror::Add(const QString &path, const QStringList &devices, const QString &mode, bool trustedOnly)
{
    if (!Syncthing::installed()) {
        return error(QStringLiteral("NotSupported"), tr("Mirrored folders needs the syncthing package."));
    }
    if (mode != QLatin1String("both") && mode != QLatin1String("send") && mode != QLatin1String("receive")) {
        return error(QStringLiteral("InvalidArgument"), QStringLiteral("mode is both, send or receive"));
    }
    if (devices.isEmpty()) {
        return error(QStringLiteral("InvalidArgument"), tr("Choose a device to mirror it with."));
    }
    for (const QString &device : devices) {
        if (!m_peers.contains(device) || !m_service->store()->device(device)) {
            return error(QStringLiteral("UnknownDevice"), device);
        }
    }
    if (!QFileInfo(path).isDir()) {
        return error(QStringLiteral("InvalidArgument"), tr("That folder isn't there any more."));
    }
    const QString problem = checkPath(path, QString());
    if (!problem.isEmpty()) {
        return error(QStringLiteral("InvalidArgument"), problem);
    }
    Folder folder;
    folder.id = newFolderId();
    folder.path = QFileInfo(path).canonicalFilePath();
    folder.devices = devices;
    folder.mode = mode;
    folder.trustedOnly = trustedOnly;
    QFile ignores(folder.path + QStringLiteral("/.stignore"));
    if (!ignores.exists() && ignores.open(QIODevice::WriteOnly)) {
        ignores.write(DefaultIgnores);
    }
    m_folders.insert(folder.id, folder);
    save();
    for (const QString &device : devices) {
        invite(folder, device);
    }
    updateEngine();
    m_reconcileTimer->start();
    announce();
    return folder.id;
}

void Mirror::Change(const QString &id, const QStringList &devices, const QString &mode, bool trustedOnly)
{
    auto it = m_folders.find(id);
    if (it == m_folders.end()) {
        error(QStringLiteral("InvalidArgument"), QStringLiteral("no such folder"));
        return;
    }
    if (mode != QLatin1String("both") && mode != QLatin1String("send") && mode != QLatin1String("receive")) {
        error(QStringLiteral("InvalidArgument"), QStringLiteral("mode is both, send or receive"));
        return;
    }
    if (devices.isEmpty()) {
        Remove(id);
        return;
    }
    for (const QString &device : devices) {
        if (!it->devices.contains(device) && !m_peers.contains(device)) {
            error(QStringLiteral("UnknownDevice"), device);
            return;
        }
    }
    for (const QString &device : std::as_const(it->devices)) {
        if (!devices.contains(device)) {
            leave(id, device);
        }
    }
    it->devices = devices;
    it->mode = mode;
    it->trustedOnly = trustedOnly;
    for (const QString &device : devices) {
        invite(*it, device);
    }
    save();
    m_reconcileTimer->start();
    announce();
}

void Mirror::Remove(const QString &id)
{
    const auto it = m_folders.constFind(id);
    if (it == m_folders.cend()) {
        return;
    }
    for (const QString &device : it->devices) {
        leave(id, device);
    }
    dropFolder(id);
}

void Mirror::Resolve(const QString &id, const QString &copy, const QString &choice)
{
    const auto at = std::find_if(m_conflicts.begin(), m_conflicts.end(), [&](const Conflict &c) {
        return c.folder == id && c.copy == copy;
    });
    if (at == m_conflicts.end() || !m_folders.contains(id)) {
        error(QStringLiteral("InvalidArgument"), QStringLiteral("no such conflict"));
        return;
    }
    const Conflict conflict = *at;
    const QString root = m_folders.value(id).path + QLatin1Char('/');
    const QString originalPath = root + conflict.original;
    const QString copyPath = root + conflict.copy;
    // What is let go goes to the bin, never straight away. Qt finds no bin
    // in a home without ~/.local/share.
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    if (choice == QLatin1String("original")) {
        if (QFile::exists(copyPath) && !QFile::moveToTrash(copyPath)) {
            error(QStringLiteral("Denied"), tr("The copy couldn't be moved to the bin."));
            return;
        }
    } else if (choice == QLatin1String("copy")) {
        if (QFile::exists(originalPath) && !QFile::moveToTrash(originalPath)) {
            error(QStringLiteral("Denied"), tr("The original couldn't be moved to the bin."));
            return;
        }
        if (!QFile::rename(copyPath, originalPath)) {
            error(QStringLiteral("Denied"), tr("The copy couldn't be put in its place."));
            return;
        }
    } else if (choice != QLatin1String("both")) {
        error(QStringLiteral("InvalidArgument"), QStringLiteral("choice is original, copy or both"));
        return;
    }
    m_conflicts.removeIf([&](const Conflict &c) {
        return c.folder == id && c.copy == copy;
    });
    for (const QString &device : m_folders.value(id).devices) {
        m_service->sendPacket(device, Packet::make(QStringLiteral("wildos.sync.resolved"),
                                                   {{QStringLiteral("folder"), id}, {QStringLiteral("copy"), copy}}));
    }
    save();
    announce();
}

// The engine runs only while something is mirrored.
void Mirror::updateEngine()
{
    if (m_folders.isEmpty()) {
        if (m_engine->running()) {
            m_engine->stop();
        }
        return;
    }
    m_engine->start();
}

// Makes the engine's config what this module says: its options, the
// linked devices that share a folder (at the address the link last saw
// them on) and the folders. Anything else in it goes.
void Mirror::reconcile()
{
    if (!m_engine->running()) {
        return;
    }
    if (m_reconcileBusy) {
        m_reconcileAgain = true;
        return;
    }
    m_reconcileBusy = true;
    m_engine->call("GET", QStringLiteral("/rest/config"), {}, [this](bool ok, const QJsonDocument &reply) {
        if (!ok) {
            m_reconcileBusy = false;
            return;
        }
        QJsonObject config = reply.object();
        const QString self = m_engine->deviceId();

        QJsonObject options = config.value(QStringLiteral("options")).toObject();
        options.insert(QStringLiteral("listenAddresses"), QJsonArray{QStringLiteral("tcp://:%1").arg(m_paths.port)});
        options.insert(QStringLiteral("globalAnnounceEnabled"), false);
        options.insert(QStringLiteral("localAnnounceEnabled"), false);
        options.insert(QStringLiteral("relaysEnabled"), false);
        options.insert(QStringLiteral("natEnabled"), false);
        options.insert(QStringLiteral("startBrowser"), false);
        options.insert(QStringLiteral("urAccepted"), -1);
        options.insert(QStringLiteral("autoUpgradeIntervalH"), 0);
        options.insert(QStringLiteral("crashReportingEnabled"), false);
        options.insert(QStringLiteral("announceLANAddresses"), false);
        options.insert(QStringLiteral("stunKeepaliveStartS"), 0);
        options.insert(QStringLiteral("setLowPriority"), true);
        config.insert(QStringLiteral("options"), options);

        const QJsonObject defaults = config.value(QStringLiteral("defaults")).toObject();
        QHash<QString, QJsonObject> oldDevices;
        for (const QJsonValue &value : config.value(QStringLiteral("devices")).toArray()) {
            oldDevices.insert(value.toObject().value(QStringLiteral("deviceID")).toString(), value.toObject());
        }
        QHash<QString, QJsonObject> oldFolders;
        for (const QJsonValue &value : config.value(QStringLiteral("folders")).toArray()) {
            oldFolders.insert(value.toObject().value(QStringLiteral("id")).toString(), value.toObject());
        }

        QJsonArray devices;
        if (oldDevices.contains(self)) {
            devices.append(oldDevices.value(self));
        }
        QSet<QString> wanted;
        for (const Folder &folder : std::as_const(m_folders)) {
            for (const QString &device : folder.devices) {
                if (m_peers.contains(device)) {
                    wanted.insert(device);
                }
            }
        }
        for (const QString &device : std::as_const(wanted)) {
            const Peer peer = m_peers.value(device);
            const DeviceRecord *record = m_service->store()->device(device);
            QJsonObject entry = oldDevices.value(peer.syncthing, defaults.value(QStringLiteral("device")).toObject());
            entry.insert(QStringLiteral("deviceID"), peer.syncthing);
            entry.insert(QStringLiteral("name"), record ? record->name : QString());
            entry.insert(QStringLiteral("addresses"), QJsonArray{engineAddress(record ? record->address : QString(), peer.port)});
            entry.insert(QStringLiteral("autoAcceptFolders"), false);
            entry.insert(QStringLiteral("introducer"), false);
            entry.insert(QStringLiteral("paused"), false);
            devices.append(entry);
        }
        config.insert(QStringLiteral("devices"), devices);

        QJsonArray folders;
        for (const Folder &folder : std::as_const(m_folders)) {
            QJsonObject entry = oldFolders.value(folder.id, defaults.value(QStringLiteral("folder")).toObject());
            QJsonArray shared{QJsonObject{{QStringLiteral("deviceID"), self}, {QStringLiteral("introducedBy"), QString()}}};
            for (const QString &device : folder.devices) {
                if (m_peers.contains(device)) {
                    shared.append(QJsonObject{{QStringLiteral("deviceID"), m_peers.value(device).syncthing}, {QStringLiteral("introducedBy"), QString()}});
                }
            }
            entry.insert(QStringLiteral("id"), folder.id);
            entry.insert(QStringLiteral("label"), QFileInfo(folder.path).fileName());
            entry.insert(QStringLiteral("path"), folder.path);
            entry.insert(QStringLiteral("type"), engineType(folder.mode));
            entry.insert(QStringLiteral("devices"), shared);
            entry.insert(QStringLiteral("paused"), folder.trustedOnly && !m_trusted);
            entry.insert(QStringLiteral("fsWatcherEnabled"), true);
            entry.insert(QStringLiteral("markerName"), QStringLiteral(".stfolder"));
            // Every conflict keeps both copies, however many there are.
            entry.insert(QStringLiteral("maxConflicts"), -1);
            // Rewind keeps earlier versions; a second copy here would only
            // take the space twice.
            entry.insert(QStringLiteral("versioning"), QJsonObject{{QStringLiteral("type"), QString()}, {QStringLiteral("params"), QJsonObject()}});
            folders.append(entry);
        }
        config.insert(QStringLiteral("folders"), folders);

        m_engine->call("PUT", QStringLiteral("/rest/config"), QJsonDocument(config), [this](bool, const QJsonDocument &) {
            m_reconcileBusy = false;
            if (m_reconcileAgain) {
                m_reconcileAgain = false;
                m_reconcileTimer->start(0);
            }
            scheduleStatus();
        });
    });
}

void Mirror::scheduleStatus()
{
    if (!m_statusTimer->isActive()) {
        m_statusTimer->start();
    }
}

void Mirror::refreshStatus()
{
    if (!m_engine->running()) {
        return;
    }
    m_engine->call("GET", QStringLiteral("/rest/system/connections"), {}, [this](bool ok, const QJsonDocument &reply) {
        if (!ok) {
            return;
        }
        m_connected.clear();
        const QJsonObject connections = reply.object().value(QStringLiteral("connections")).toObject();
        for (auto it = connections.begin(); it != connections.end(); ++it) {
            m_connected.insert(it.key(), it.value().toObject().value(QStringLiteral("connected")).toBool());
        }
        announce();
    });
    for (const Folder &folder : std::as_const(m_folders)) {
        const QString id = folder.id;
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("folder"), id);
        m_engine->call("GET", QStringLiteral("/rest/db/status?") + query.toString(QUrl::FullyEncoded), {}, [this, id](bool ok, const QJsonDocument &reply) {
            auto it = m_folders.find(id);
            if (!ok || it == m_folders.end()) {
                return;
            }
            const QJsonObject status = reply.object();
            it->engineState = status.value(QStringLiteral("state")).toString();
            it->error = it->engineState == QLatin1String("error") ? status.value(QStringLiteral("error")).toString() : QString();
            if (it->engineState == QLatin1String("idle")) {
                it->scanned = true;
            }
            it->needItems = status.value(QStringLiteral("needTotalItems")).toInteger();
            it->base = it->needItems > 0 ? qMax(it->base, it->needItems) : 0;
            announce();
        });
        for (const QString &device : folder.devices) {
            if (!m_peers.contains(device)) {
                continue;
            }
            QUrlQuery remote = query;
            remote.addQueryItem(QStringLiteral("device"), m_peers.value(device).syncthing);
            m_engine->call("GET", QStringLiteral("/rest/db/completion?") + remote.toString(QUrl::FullyEncoded), {},
                           [this, id, device](bool ok, const QJsonDocument &reply) {
                               auto it = m_folders.find(id);
                               if (!ok || it == m_folders.end()) {
                                   return;
                               }
                               const QJsonObject completion = reply.object();
                               it->remoteNeed.insert(device, completion.value(QStringLiteral("needItems")).toInteger()
                                                                 + completion.value(QStringLiteral("needDeletes")).toInteger());
                               qint64 total = 0;
                               for (const qint64 n : std::as_const(it->remoteNeed)) {
                                   total += n;
                               }
                               it->remoteBase = total > 0 ? qMax(it->remoteBase, total) : 0;
                               announce();
                           });
        }
    }
}

void Mirror::onEvent(const QString &type, const QJsonObject &data)
{
    if (type == QLatin1String("LocalIndexUpdated")) {
        const QString folder = data.value(QStringLiteral("folder")).toString();
        for (const QJsonValue &name : data.value(QStringLiteral("filenames")).toArray()) {
            if (name.toString().contains(QLatin1String(".sync-conflict-"))) {
                handleConflictFile(folder, name.toString(), false);
            }
        }
    } else if (type == QLatin1String("StateChanged")) {
        auto it = m_folders.find(data.value(QStringLiteral("folder")).toString());
        if (it != m_folders.end() && data.value(QStringLiteral("to")).toString() == QLatin1String("idle")) {
            it->scanned = true;
        }
    }
    scheduleStatus();
}

void Mirror::walkForConflicts(const QString &folderId)
{
    const QString root = m_folders.value(folderId).path;
    if (root.isEmpty()) {
        return;
    }
    QDirIterator it(root, {QStringLiteral("*.sync-conflict-*")}, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        handleConflictFile(folderId, QDir(root).relativeFilePath(it.next()), false);
    }
}

// The device id in a conflict copy's name is the device that made the
// copy, which renames it here at once. A copy another device made is that
// device's to rename; if it is still here two minutes later (that device
// is off, or is not running Loomra OS) it is renamed here instead.
void Mirror::handleConflictFile(const QString &folderId, const QString &relative, bool late)
{
    const auto folder = m_folders.constFind(folderId);
    if (folder == m_folders.cend()) {
        return;
    }
    const QRegularExpressionMatch match = ConflictName.match(relative);
    if (!match.hasMatch() || !QFile::exists(folder->path + QLatin1Char('/') + relative)) {
        return;
    }
    const QString maker = match.captured(2);
    if (maker != shortId(m_engine->deviceId()) && !late) {
        QTimer::singleShot(2 * 60 * 1000, this, [this, folderId, relative] {
            handleConflictFile(folderId, relative, true);
        });
        return;
    }
    // The name says whose edit the copy holds. That is the id in it when
    // this device's own edit lost, but when an incoming edit lost it is the
    // winner's id, so the engine is asked who made the version that kept
    // the name: whoever else shares the folder made the copy's.
    const QString original = match.captured(1) + match.captured(3);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("folder"), folderId);
    query.addQueryItem(QStringLiteral("file"), original);
    m_engine->call("GET", QStringLiteral("/rest/db/file?") + query.toString(QUrl::FullyEncoded), {},
                   [this, folderId, relative, match](bool ok, const QJsonDocument &reply) {
                       const auto folder = m_folders.constFind(folderId);
                       const QString path = folder == m_folders.cend() ? QString() : folder->path + QLatin1Char('/') + relative;
                       if (path.isEmpty() || !QFile::exists(path)) {
                           return;
                       }
                       const QString embedded = match.captured(2);
                       const QString winner = ok ? shortId(reply.object().value(QStringLiteral("global")).toObject()
                                                               .value(QStringLiteral("modifiedBy")).toString())
                                                 : QString();
                       QString editor = embedded;
                       if (winner == embedded) {
                           QStringList sharing{shortId(m_engine->deviceId())};
                           for (const QString &device : folder->devices) {
                               sharing.append(shortId(m_peers.value(device).syncthing));
                           }
                           sharing.removeAll(winner);
                           sharing.removeAll(QString());
                           editor = sharing.size() == 1 ? sharing.first() : QString();
                       }
                       QString name = nameForShortId(editor);
                       name.replace(QLatin1Char('/'), QLatin1Char('-'));
                       const QString base = match.captured(1);
                       const QString suffix = match.captured(3);
                       QString copy = base + QStringLiteral(" (%1)").arg(name) + suffix;
                       for (int n = 2; QFile::exists(folder->path + QLatin1Char('/') + copy); ++n) {
                           copy = base + QStringLiteral(" (%1 %2)").arg(name).arg(n) + suffix;
                       }
                       if (QFile::rename(path, folder->path + QLatin1Char('/') + copy)) {
                           recordConflict({folderId, base + suffix, copy, name}, true);
                       }
                   });
}

void Mirror::recordConflict(const Conflict &conflict, bool tell)
{
    for (const Conflict &c : std::as_const(m_conflicts)) {
        if (c.folder == conflict.folder && c.copy == conflict.copy) {
            return;
        }
    }
    m_conflicts.append(conflict);
    save();
    if (tell) {
        for (const QString &device : m_folders.value(conflict.folder).devices) {
            m_service->sendPacket(device, Packet::make(QStringLiteral("wildos.sync.conflict"),
                                                       {{QStringLiteral("folder"), conflict.folder},
                                                        {QStringLiteral("original"), conflict.original},
                                                        {QStringLiteral("copy"), conflict.copy},
                                                        {QStringLiteral("device"), conflict.device}}));
        }
    }
    announce();
}

QJsonObject Mirror::describe(const Folder &folder) const
{
    QJsonArray devices;
    QStringList waitingFor;
    qint64 remoteNeed = 0;
    bool sending = false;
    bool anyConnected = false;
    for (const QString &device : folder.devices) {
        const QString syncthing = m_peers.value(device).syncthing;
        const bool connected = !syncthing.isEmpty() && m_connected.value(syncthing);
        anyConnected = anyConnected || connected;
        const qint64 need = folder.remoteNeed.value(device, syncthing.isEmpty() ? 1 : 0);
        if (need > 0 && connected) {
            sending = true;
            remoteNeed += need;
        }
        if (!connected && (need > 0 || folder.needItems > 0 || !folder.remoteNeed.contains(device))) {
            waitingFor.append(deviceName(device));
        }
        devices.append(QJsonObject{{QStringLiteral("id"), device},
                                   {QStringLiteral("name"), deviceName(device)},
                                   {QStringLiteral("reachable"), connected}});
    }
    QJsonArray conflicts;
    for (const Conflict &c : m_conflicts) {
        if (c.folder == folder.id && QFile::exists(folder.path + QLatin1Char('/') + c.copy)) {
            conflicts.append(QJsonObject{{QStringLiteral("original"), c.original},
                                         {QStringLiteral("copy"), c.copy},
                                         {QStringLiteral("device"), c.device}});
        }
    }

    QString state = QStringLiteral("uptodate");
    qint64 done = 0;
    qint64 total = 0;
    QString problem;
    if (!Syncthing::installed()) {
        state = QStringLiteral("error");
        problem = tr("The syncthing package is missing.");
    } else if (folder.trustedOnly && !m_trusted) {
        state = QStringLiteral("untrusted");
    } else if (!m_engine->running()) {
        state = QStringLiteral("starting");
    } else if (!QFileInfo(folder.path).isDir()) {
        state = QStringLiteral("error");
        problem = tr("The folder isn't there any more.");
    } else if (!folder.error.isEmpty()) {
        state = QStringLiteral("error");
        problem = folder.error;
    } else if (folder.needItems > 0 && anyConnected) {
        state = QStringLiteral("receiving");
        total = folder.base;
        done = folder.base - folder.needItems;
    } else if (sending) {
        state = QStringLiteral("sending");
        total = qMax(folder.remoteBase, remoteNeed);
        done = total - remoteNeed;
    } else if (!conflicts.isEmpty()) {
        state = QStringLiteral("conflicts");
    } else if (!waitingFor.isEmpty()) {
        state = QStringLiteral("waiting");
    } else if (!folder.scanned) {
        state = QStringLiteral("scanning");
    }
    return {
        {QStringLiteral("id"), folder.id},
        {QStringLiteral("name"), QFileInfo(folder.path).fileName()},
        {QStringLiteral("path"), folder.path},
        {QStringLiteral("mode"), folder.mode},
        {QStringLiteral("trustedOnly"), folder.trustedOnly},
        {QStringLiteral("devices"), devices},
        {QStringLiteral("state"), state},
        {QStringLiteral("done"), done},
        {QStringLiteral("total"), total},
        {QStringLiteral("waitingFor"), QJsonArray::fromStringList(waitingFor)},
        {QStringLiteral("conflicts"), conflicts},
        {QStringLiteral("error"), problem},
    };
}
