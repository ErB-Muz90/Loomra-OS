#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <sys/stat.h>
#include <sys/types.h>

// Settings > System > Storage: what is using the space on a drive, in
// Windows 11's categories. Only QtCore and POSIX, so the tests can point
// every path at a temporary tree. Runs on a worker thread; nothing here
// touches QML.
namespace StorageScan
{

// Disk use of folder trees as `du -x` counts it: blocks really in use, each
// hard-linked file once, symbolic links never followed, and never into
// another filesystem (a network mount, a USB stick, or on Btrfs another
// subvolume such as a restore point). A claimed folder's bytes go to its own
// category instead of the walk's.
class Walker
{
public:
    struct Child {
        QString name;
        QString path;
        qint64 bytes = 0;
        bool dir = false;
    };
    // What one walk found: bytes per category, the children of the walk's
    // root and of each claimed folder (for the biggest-folders lists), and
    // the claimed folders that could not be read.
    struct Tally {
        QHash<QString, qint64> bytes;
        QHash<QString, QList<Child>> children;
        QSet<QString> unreadable;
    };

    Walker(const std::atomic_bool *cancel = nullptr, std::atomic<qint64> *progress = nullptr);

    // Walks root, whose own unclaimed bytes are rootCategory's; claims maps
    // absolute folder paths to categories. listRoot keeps root's children.
    void walk(const QString &root, const QString &rootCategory, const QHash<QString, QString> &claims, Tally &out,
              bool listRoot = true);

    bool cancelled() const { return m_cancel && m_cancel->load(); }
    // Mount points to step around without a stat.
    void setMountPoints(const QSet<QByteArray> &points);
    // Unclaimed folders whose children are kept as well.
    void setListed(const QStringList &paths);

private:
    qint64 walkDir(const QByteArray &path, dev_t dev, const QString &category, const QHash<QByteArray, QString> &claims,
                   Tally &out, QList<Child> *children, int depth);
    qint64 counted(const struct stat &st);

    const std::atomic_bool *m_cancel;
    std::atomic<qint64> *m_progress;
    // Only files with more than one link are remembered, as du does, so
    // the set stays small.
    QSet<QPair<quint64, quint64>> m_seen;
    QSet<QByteArray> m_mountPoints;
    QSet<QByteArray> m_listed;
};

// Where everything is read from. The defaults are the real system's; the
// tests replace them.
struct Places {
    QString mount = QStringLiteral("/");
    bool systemDrive = true;
    QString home;
    // Documents, Pictures, Videos, Music, Downloads and Desktop, by key.
    QHash<QString, QString> userFolders;
    // Other people's home folders: path to the name to show.
    QList<QPair<QString, QString>> otherHomes;
    QStringList systemRoots = {QStringLiteral("/var"), QStringLiteral("/etc"), QStringLiteral("/boot")};
    QStringList tempRoots = {QStringLiteral("/tmp")};
    QString dpkgStatus = QStringLiteral("/var/lib/dpkg/status");
    QString swaps = QStringLiteral("/proc/swaps");
    QString systemFlatpak = QStringLiteral("/var/lib/flatpak");
    QString winmode = QStringLiteral("/var/lib/wildos/winmode");
    QString restorePoints = QStringLiteral("/var/lib/wildos/restore-points");
    QString btrfsSnapshots = QStringLiteral("/.snapshots");
    QStringList systemTemp = {QStringLiteral("/var/cache/apt/archives"), QStringLiteral("/var/tmp"),
                              QStringLiteral("/var/log/journal")};
    // Whether a path is on the drive being scanned. Defaults to comparing
    // the block device behind it with the drive's.
    std::function<bool(const QString &)> onDrive;
    // `flatpak list` for each installation, or none in the tests.
    bool askFlatpak = true;
};

// Fills in the real home, user folders, other people and onDrive for the
// drive mounted at mount.
Places placesFor(const QString &mount, bool systemDrive);

// The whole breakdown for one drive: {mount, total, used, free,
// categories: [{key, bytes, known, parts: [{key, bytes, known, count}],
// items: [{name, path, bytes, dir}]}]}, categories largest first. "other"
// is whatever the drive uses that no other category accounts for.
QVariantMap scan(const Places &places, const std::atomic_bool *cancel = nullptr, std::atomic<qint64> *progress = nullptr);

// Parsers the scan uses, here for the tests.
qint64 dpkgInstalledBytes(const QString &statusPath, int *count = nullptr, QList<QPair<QString, qint64>> *largest = nullptr);
qint64 humanBytes(const QString &text);
QStringList steamLibraries(const QString &home);

}
