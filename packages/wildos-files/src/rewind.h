#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

#include <functional>

class QProcess;

// Rewind: earlier versions of a file, from two places shown as one list.
// On this PC, the snapshots of /home that wildos-recovery's rewind tool
// keeps in /.snapshots/rewind (read through its world-readable index and
// the files' own permissions); on the backup drive, the Backup app's
// backups, asked for through `wildos-backup --versions` and its other
// commands for other apps (wildos-backup src/rewindcli.h).
//
// A version, as QML gets it: { source "pc" or "drive", snapshot, time,
// label, size, dir, path (the copy on this PC, for "pc") }.
class Rewind : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Versions are kept on this PC, or a backup drive is set up.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool onThisPc READ onThisPc NOTIFY changed)
    Q_PROPERTY(bool onDrive READ onDrive NOTIFY changed)

public:
    static Rewind *instance();
    static Rewind *create(QQmlEngine *, QJSEngine *);

    bool available() const
    {
        return onThisPc() || onDrive();
    }
    bool onThisPc() const;
    bool onDrive() const;

    // Whether this item can have earlier versions at all.
    Q_INVOKABLE bool covers(const QUrl &url) const;
    // Newest first, each a different version from the one before it and
    // from the file as it is now. Versions on the drive are the ones found
    // the last time fetch() asked.
    Q_INVOKABLE QVariantList versions(const QUrl &url) const;
    // Asks the backup drive in the background; versionsChanged follows.
    Q_INVOKABLE void fetch(const QUrl &url);
    Q_INVOKABLE bool fetching(const QUrl &url) const;
    // What the menu says under "No earlier versions yet.": how they come.
    Q_INVOKABLE QString emptyText() const;
    // "Now", "5 minutes ago", "Yesterday", "3 weeks ago".
    Q_INVOKABLE QString whenText(const QDateTime &when) const;

    // A read-only copy to look at; nothing else changes.
    Q_INVOKABLE void open(const QVariantMap &version, const QUrl &live);
    // "<name> (<when>).<ext>" beside the file.
    Q_INVOKABLE void putBackCopy(const QVariantMap &version, const QUrl &live);
    // The file goes back; the present is saved as a version first (or, where
    // versions can't be kept, goes to the Recycle Bin) so this can be undone.
    Q_INVOKABLE void putBack(const QVariantMap &version, const QUrl &live);

    // The backups on the drive, oldest first, as last seen: [{ id, time }].
    QVariantList driveSnapshots() const
    {
        return m_driveSnapshots;
    }
    Q_INVOKABLE void refreshDrive();
    // This PC's versions, newest first: [{ id, time }].
    QList<QPair<QString, QDateTime>> pcSnapshots() const;
    // The copy of `livePath` in this PC's version `id`, or empty.
    QString pcPath(const QString &id, const QString &livePath) const;

Q_SIGNALS:
    void changed();
    void versionsChanged(const QUrl &url);
    void driveChanged();
    // A version was put back, so a timeline showing it reloads.
    void putBackDone(const QUrl &live);

private:
    explicit Rewind(QObject *parent = nullptr);
    using Done = std::function<void(bool ok, const QString &error)>;
    // The version written to `target`, which must not exist.
    void materialise(const QVariantMap &version, const QString &livePath, const QString &target, Done done);
    void saveFirst(std::function<void(bool saved)> done);
    void finishPutBack(const QVariantMap &version, const QString &livePath);
    QString backupProgram() const;
    QString copyName(const QString &livePath, const QDateTime &when) const;

    struct DriveVersions {
        QVariantList list;
        QDateTime fetched;
    };
    QHash<QString, DriveVersions> m_drive;
    QHash<QString, QPointer<QProcess>> m_fetches;
    QVariantList m_driveSnapshots;
    QPointer<QProcess> m_status;
};

// One folder as it was, for the timeline: a stop for every version of
// this PC and every older backup, and what was in the folder at the one
// picked, each item marked against the folder as it is now.
class RewindFolder : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY folderChanged)
    // Oldest first, the last one now: [{ source, snapshot, time, label, tick }]
    Q_PROPERTY(QVariantList moments READ moments NOTIFY momentsChanged)
    Q_PROPERTY(int position READ position WRITE setPosition NOTIFY positionChanged)
    // [{ name, shownName, dir, size, sizeText, mtime, dateText, icon, status
    //   ("same", "different" or "deleted"), url }]
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(bool listing READ listing NOTIFY entriesChanged)
    // A sentence when the drive couldn't be read for this point.
    Q_PROPERTY(QString problem READ problem NOTIFY entriesChanged)

public:
    explicit RewindFolder(QObject *parent = nullptr);

    QUrl folder() const
    {
        return m_folder;
    }
    void setFolder(const QUrl &folder);
    QVariantList moments() const
    {
        return m_moments;
    }
    int position() const
    {
        return m_position;
    }
    void setPosition(int position);
    QVariantList entries() const
    {
        return m_entries;
    }
    bool listing() const
    {
        return m_listing;
    }
    QString problem() const
    {
        return m_problem;
    }

    // The version of an entry at the point picked, for Rewind's actions.
    Q_INVOKABLE QVariantMap version(int row) const;
    Q_INVOKABLE QUrl liveUrl(int row) const;
    Q_INVOKABLE void reload();

Q_SIGNALS:
    void folderChanged();
    void momentsChanged();
    void positionChanged();
    void entriesChanged();

private:
    void buildMoments();
    void list();
    void setEntries(QVariantList entries, const QString &problem);
    QVariantMap entry(const QString &name, bool dir, double size, const QDateTime &mtime, const QString &url) const;

    QUrl m_folder;
    QVariantList m_moments;
    int m_position = -1;
    QVariantList m_entries;
    bool m_listing = false;
    QString m_problem;
    QPointer<QProcess> m_process;
};
