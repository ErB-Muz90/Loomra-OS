#pragma once

#include <KACL>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

class KJob;

// Properties > Security: who can open and change an item, as Windows lists
// it. The owner, the item's group and everyone else come from the Linux
// permission bits; named people and groups from its POSIX ACL. Each entry
// carries read, write and execute; the page turns those into Windows' Full
// control, Modify, Read & execute, Read and Write.
//
// The owner changes them directly (an ACL rides along with the chmod, as
// KDE's own Properties does it). Anyone else, and changing the owner,
// goes through kio-admin, the same administrator Continue that opens a
// protected folder; kio-admin sets permission bits and owners but not
// ACLs, so named entries stay as they are that way.
class Permissions : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // False on drives that don't keep Linux permissions (FAT32, exFAT,
    // NTFS, network shares), where the page only says so.
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(bool isDir READ isDir NOTIFY changed)
    Q_PROPERTY(QString owner READ owner NOTIFY changed)
    Q_PROPERTY(bool ownedByMe READ ownedByMe NOTIFY changed)
    // Named people and groups can be added on this drive.
    Q_PROPERTY(bool aclSupported READ aclSupported NOTIFY changed)
    // [{ key, kind, name, display, bits }], bits 4 read, 2 write, 1 execute;
    // kind is owner, group, other, user or namedgroup. What Edit changes,
    // until apply() or reset().
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY entriesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit Permissions(QObject *parent = nullptr);

    QUrl url() const { return m_url; }
    void setUrl(const QUrl &url);
    bool loading() const { return m_loading; }
    bool supported() const { return m_supported; }
    QString path() const { return m_path; }
    bool isDir() const { return m_isDir; }
    QString owner() const { return m_owner; }
    bool ownedByMe() const { return m_ownedByMe; }
    bool aclSupported() const { return m_aclSupported; }
    QVariantList entries() const { return m_entries; }
    bool dirty() const { return m_entries != m_saved; }
    bool busy() const { return m_job != nullptr; }

    Q_INVOKABLE void setBits(const QString &key, int bits);
    Q_INVOKABLE void addEntry(const QString &kind, const QString &name);
    Q_INVOKABLE void removeEntry(const QString &key);
    Q_INVOKABLE void reset();
    // Writes the edited entries; asAdmin goes through kio-admin.
    Q_INVOKABLE void apply(bool asAdmin);
    Q_INVOKABLE void changeOwner(const QString &user);
    // People and groups on this computer that can be added: [{ kind, name,
    // display }], people first.
    Q_INVOKABLE QVariantList accounts() const;
    Q_INVOKABLE void reload();

Q_SIGNALS:
    void urlChanged();
    void changed();
    void entriesChanged();
    void busyChanged();
    void applied();
    void failed(const QString &message);

private:
    void read(const KACL &acl, uint ownerId, const QString &group);
    QUrl adminUrl() const;
    void watch(KJob *job);

    QUrl m_url;
    bool m_loading = false;
    bool m_supported = false;
    QString m_path;
    bool m_isDir = false;
    QString m_owner;
    QString m_group;
    bool m_ownedByMe = false;
    bool m_aclSupported = false;
    bool m_extended = false;
    QVariantList m_entries;
    QVariantList m_saved;
    QPointer<KJob> m_job;
    QPointer<KJob> m_stat;
};
