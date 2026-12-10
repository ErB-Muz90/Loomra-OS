#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

class QDBusInterface;

// Settings > Linked devices > Mirrored folders, through wildos-link's
// org.wildos.Link.Mirror (data/org.wildos.Link.Mirror.xml in wildos-link).
// The daemon does the work; this only lists, asks and words the errors.
class MirroredFolders : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // wildos-link and its engine are on this PC.
    Q_PROPERTY(bool installed READ installed CONSTANT)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    // As Folders() gives them (see the interface file).
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    // Linked devices that can mirror: {id, name, reachable}.
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)

public:
    explicit MirroredFolders(QObject *parent = nullptr);

    bool installed() const { return m_installed; }
    bool loaded() const { return m_loaded; }
    QVariantList folders() const { return m_folders; }
    QVariantList devices() const { return m_devices; }
    QString homePath() const;

    Q_INVOKABLE void refresh();
    // Why a picked folder can't be mirrored, in words, or empty.
    Q_INVOKABLE QString problem(const QUrl &folder, const QString &exceptId = QString()) const;
    Q_INVOKABLE QString localPath(const QUrl &folder) const;
    Q_INVOKABLE void add(const QUrl &folder, const QStringList &devices, const QString &mode, bool trustedOnly);
    Q_INVOKABLE void change(const QString &id, const QStringList &devices, const QString &mode, bool trustedOnly);
    Q_INVOKABLE void remove(const QString &id);
    // choice: original, copy or both.
    Q_INVOKABLE void resolve(const QString &id, const QString &copy, const QString &choice);
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void showFolder(const QString &path);
    // The folders shared with one linked device, by name, for its row.
    Q_INVOKABLE QStringList foldersWith(const QString &deviceId) const;

Q_SIGNALS:
    void changed();
    // A call worked (what: add, change, remove, resolve).
    void done(const QString &what);
    void failed(const QString &message);

private Q_SLOTS:
    void onChanged();

private:
    QDBusInterface *mirror();
    void call(const QString &what, const QString &method, const QVariantList &args);

    bool m_installed = false;
    bool m_loaded = false;
    bool m_signalConnected = false;
    QDBusInterface *m_mirror = nullptr;
    QVariantList m_folders;
    QVariantList m_devices;
};
