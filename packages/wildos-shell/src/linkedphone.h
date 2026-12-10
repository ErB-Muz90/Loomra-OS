#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class QDBusInterface;
class QFileSystemWatcher;

// The linked phone for the taskbar's phone icon: whether one is paired,
// whether it is in reach, its battery, and the files it sent lately. It
// reads the paired list from wildos-link's own file first and only talks to
// the service (starting it) once a phone is there, so a computer with no
// phone runs nothing for it.
class LinkedPhone : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool paired READ paired NOTIFY changed)
    Q_PROPERTY(bool reachable READ reachable NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    // -1 while unknown.
    Q_PROPERTY(int battery READ battery NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    // Whether the phone can ring from here (connected, switched on both ends).
    Q_PROPERTY(bool canRing READ canRing NOTIFY changed)
    // Whether its hotspot can be asked for from here.
    Q_PROPERTY(bool canHotspot READ canHotspot NOTIFY changed)
    // Newest first: {name, path, when (ms)}, files that are still there.
    Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY recentChanged)

public:
    explicit LinkedPhone(QObject *parent = nullptr);

    bool paired() const { return !m_id.isEmpty(); }
    bool reachable() const { return m_reachable; }
    QString name() const { return m_name; }
    int battery() const { return m_battery; }
    bool charging() const { return m_charging; }
    bool canRing() const { return m_canRing; }
    bool canHotspot() const { return m_canHotspot; }
    QVariantList recentFiles() const { return m_recent; }

    Q_INVOKABLE void ring();
    // Asks the phone to share its connection; the link joins it.
    Q_INVOKABLE void hotspot();
    Q_INVOKABLE void refreshRecent();

Q_SIGNALS:
    void changed();
    void recentChanged();

private Q_SLOTS:
    void onDeviceChanged(const QString &id, const QVariantMap &device);
    void onDeviceRemoved(const QString &id);

private:
    void readPaired();
    void connectService();
    void apply(const QVariantMap &device);

    QString m_directory;
    QFileSystemWatcher *m_watcher;
    bool m_connected = false;
    bool m_started = false;
    QString m_id;
    QString m_name;
    bool m_reachable = false;
    int m_battery = -1;
    bool m_charging = false;
    bool m_canRing = false;
    bool m_canHotspot = false;
    QVariantList m_recent;
};
