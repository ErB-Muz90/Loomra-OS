#pragma once

#include <KConfigWatcher>
#include <KSharedConfig>

#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

// The screen saver's choices, kept in wildosrc [ScreenSaver] with each
// saver's own in a group under it ([ScreenSaver][warp]). Settings writes
// them through this; the screen saver in KWin reads them through it too and
// follows each change as it is made.
class ScreenSaverSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QString saver READ saver WRITE setSaver NOTIFY changed)
    // Minutes without use before it starts.
    Q_PROPERTY(int startAfter READ startAfter WRITE setStartAfter NOTIFY changed)
    Q_PROPERTY(bool askPassword READ askPassword WRITE setAskPassword NOTIFY changed)
    // Starts as soon as the screen locks (Settings > Screen lock).
    Q_PROPERTY(bool onLock READ onLock WRITE setOnLock NOTIFY changed)
    // Goes up with every change, for bindings on options().
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit ScreenSaverSettings(QObject *parent = nullptr);

    static QString defaultSaver();

    bool enabled() const;
    void setEnabled(bool on);
    QString saver() const;
    void setSaver(const QString &saver);
    int startAfter() const;
    void setStartAfter(int minutes);
    bool askPassword() const;
    void setAskPassword(bool on);
    bool onLock() const;
    void setOnLock(bool on);
    int revision() const { return m_revision; }

    // One saver's own choices, as written; a saver fills in what is missing.
    Q_INVOKABLE QVariantMap options(const QString &saver) const;
    Q_INVOKABLE void setOption(const QString &saver, const QString &key, const QVariant &value);

    // Runs the saver now, full screen, until the next key press or click.
    Q_INVOKABLE void preview(const QString &saver);

Q_SIGNALS:
    void changed();

private:
    KConfigGroup group() const;
    void write(const char *key, const QVariant &value);

    KSharedConfig::Ptr m_config;
    KConfigWatcher::Ptr m_watcher;
    int m_revision = 0;
};
