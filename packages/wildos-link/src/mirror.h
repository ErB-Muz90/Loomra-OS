#pragma once

#include <QDBusContext>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>

#include <functional>

class QFileSystemWatcher;
class QTimer;
class Service;
class Syncthing;

// Mirrored folders: a folder kept the same on this PC and the linked
// devices chosen for it, straight between them on the local network.
// Syncthing (syncthing.h) moves the files; this module decides what it
// may do. Devices and folders reach it only through the linked session,
// so it never accepts a device that is not linked, and a linked device's
// invitation is taken without asking, into the same folder under home.
//
// Packets (feature "sync"), each body JSON:
//   wildos.sync.hello     {syncthing, port, answer}  the engine's device id
//                         and port; sent when a device comes near
//   wildos.sync.invite    {folder, name, path, mode, trustedOnly, devices}
//                         path is relative to home; mode is the sender's
//                         (both, send, receive); devices are the link ids
//                         that share it
//   wildos.sync.leave     {folder}  this device stops mirroring it with you
//   wildos.sync.conflict  {folder, original, copy, device}
//   wildos.sync.resolved  {folder, copy}
//
// D-Bus: org.wildos.Link.Mirror at /org/wildos/Link/Mirror on the same
// name as the daemon (data/org.wildos.Link.Mirror.xml).
//
// Syncthing runs only while at least one folder is mirrored. Conflict
// copies it makes (Notes.sync-conflict-20261210-101500-ABCDEFG.odt) are
// renamed by the device that made them, after the device whose edit
// they hold ("Notes (Laptop).odt"), and listed for review on every device
// sharing the folder.
class Mirror : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Link.Mirror")

public:
    struct Paths {
        QString home;    // the person's home folder; folders live under it
        QString state;   // mirror.json and the engine's directory
        QString socket;  // the engine's API socket
        quint16 port = 1719;
    };
    // onBus false leaves D-Bus alone (the self-test runs two in one process).
    Mirror(Service *service, const Paths &paths, bool onBus = true);
    ~Mirror() override;

    static Paths defaultPaths();

    // Whether this PC is on a network marked Home. The default reads
    // /etc/wildos/firewall.json against NetworkManager's active networks.
    void setTrustCheck(std::function<bool()> check);
    // Look again (the network or the trust check changed).
    void networkChanged();
    Syncthing *engine() const { return m_engine; }

public Q_SLOTS:
    // Every mirrored folder with what it is doing, as JSON text: an array
    // of {id, name, path, mode, trustedOnly, devices: [{id, name,
    // reachable}], state, done, total, waitingFor: [names], conflicts:
    // [{original, copy, device}], error}. state is one of starting,
    // scanning, uptodate, sending, receiving, waiting, untrusted,
    // conflicts, error.
    QString Folders();
    // Linked devices that can mirror (they run Loomra OS and said so), as
    // JSON text: [{id, name, reachable}].
    QString Devices();
    // The names of the folders mirrored with one device, for its row in
    // Linked devices.
    QStringList FoldersWith(const QString &deviceId);
    // Starts mirroring a folder under home. mode is "both", "send" (from
    // this PC only) or "receive" (to this PC only). Returns its id.
    QString Add(const QString &path, const QStringList &devices, const QString &mode, bool trustedOnly);
    void Change(const QString &id, const QStringList &devices, const QString &mode, bool trustedOnly);
    // Stops mirroring it here. The files stay.
    void Remove(const QString &id);
    // choice: "original" keeps the original and moves the copy to the
    // bin, "copy" puts the copy in the original's place (the original
    // goes to the bin), "both" keeps both and takes it off the list.
    void Resolve(const QString &id, const QString &copy, const QString &choice);

Q_SIGNALS:
    // Anything in Folders() or Devices() changed.
    void Changed();

private Q_SLOTS:
    void onNetworkSignal();

private:
    struct Folder {
        QString id;
        QString path;  // absolute
        QStringList devices;  // link ids
        QString mode;  // both, send, receive
        bool trustedOnly = true;
        // What the engine says, for the list.
        QString engineState;
        QString error;
        qint64 needItems = 0;
        qint64 base = 0;
        QHash<QString, qint64> remoteNeed;
        qint64 remoteBase = 0;
        bool scanned = false;
    };
    struct Peer {
        QString syncthing;
        quint16 port = 0;
    };
    struct Conflict {
        QString folder;
        QString original;
        QString copy;
        QString device;
    };

    void load();
    void save();
    void onPacket(const QString &type, const QString &deviceId, const QString &body);
    void onNear(const QString &deviceId);
    void sendHello(const QString &deviceId, bool answer);
    void invite(const Folder &folder, const QString &deviceId);
    void leave(const QString &folderId, const QString &deviceId);
    void acceptInvite(const QString &deviceId, const QJsonObject &body);
    void forgetDevice(const QString &deviceId);
    void dropFolder(const QString &id);
    QString checkPath(const QString &path, const QString &except) const;
    QString deviceName(const QString &deviceId) const;
    QString nameForShortId(const QString &shortId) const;
    bool reachable(const QString &deviceId) const;
    bool trusted() const { return m_trusted; }

    void updateEngine();
    void reconcile();
    void refreshStatus();
    void scheduleStatus();
    void onEvent(const QString &type, const QJsonObject &data);
    // late: the two minutes a copy holding another device's edit waits are up.
    void handleConflictFile(const QString &folderId, const QString &relative, bool late);
    void walkForConflicts(const QString &folderId);
    void recordConflict(const Conflict &conflict, bool tell);
    void announce();
    QJsonObject describe(const Folder &folder) const;
    QString error(const QString &name, const QString &message);

    Service *m_service;
    Paths m_paths;
    Syncthing *m_engine;
    QHash<QString, Folder> m_folders;
    QHash<QString, Peer> m_peers;
    QList<Conflict> m_conflicts;
    // Leaves a device has not heard yet: device id to folder ids.
    QHash<QString, QStringList> m_pendingLeaves;
    QHash<QString, bool> m_connected;
    std::function<bool()> m_trustCheck;
    bool m_trusted = false;
    QTimer *m_statusTimer;
    QTimer *m_reconcileTimer;
    QTimer *m_networkTimer;
    QFileSystemWatcher *m_watcher = nullptr;
    bool m_reconcileAgain = false;
    bool m_reconcileBusy = false;
    bool m_announcePending = false;
};
