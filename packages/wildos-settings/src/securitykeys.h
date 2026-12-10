#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class QFileSystemWatcher;

// Security keys (a YubiKey or any FIDO2/U2F key) for Settings > Accounts >
// Sign-in options. The list is read from /etc/wildos/security-keys/keys.json,
// which anyone can read; adding and removing go through
// /usr/libexec/wildos/settings-security-keys as root, which only ever acts
// for this account.
class SecurityKeys : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // This account's keys: {id, name, added (ms since the epoch)}.
    Q_PROPERTY(QVariantList keys READ keys NOTIFY changed)
    // A FIDO key is plugged in now.
    Q_PROPERTY(bool plugged READ plugged NOTIFY pluggedChanged)
    // "" when idle, "add" while waiting for the touch, or the id being
    // removed.
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)

public:
    explicit SecurityKeys(QObject *parent = nullptr);

    QVariantList keys() const { return m_keys; }
    bool plugged() const { return m_plugged; }
    QString busy() const { return m_busy; }

    Q_INVOKABLE void add();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void cancel();
    // Looks for a key being plugged in or out while the add dialog is open.
    Q_INVOKABLE void watch(bool on);

Q_SIGNALS:
    void changed();
    void pluggedChanged();
    void busyChanged();
    // "added" or "removed", with the key's name.
    void done(const QString &what, const QString &name);
    void failed(const QString &reason);

private:
    void load();
    void checkPlugged();
    void run(const QStringList &args, const QString &busy, const QString &name);

    QVariantList m_keys;
    bool m_plugged = false;
    QString m_busy;
    QFileSystemWatcher *m_watcher = nullptr;
    class QTimer *m_poll = nullptr;
    class QProcess *m_process = nullptr;
};
