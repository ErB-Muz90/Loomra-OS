#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>

// Arrange windows automatically (Multitasking > Arrange windows): the
// layout of each desktop on each screen, the layouts Windows key + Shift +
// Space steps through, gaps and the apps that always float. wildos-shell's
// wildos_tiling KWin plugin does the arranging and owns org.kde.KWin
// /Tiling; until KWin has loaded it (the first sign-in after the update)
// the choices go straight into kwinrc, where it reads them as it starts.
class Arranging : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The plugin is running in this session.
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // Any desktop on any screen has a layout.
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(bool gaps READ gaps WRITE setGaps NOTIFY changed)
    // The scrolling strip's direction: Auto (sideways, up and down on a
    // screen turned upright), Sideways or UpAndDown.
    Q_PROPERTY(QString stripDirection READ stripDirection WRITE setStripDirection NOTIFY changed)
    // In the order the key steps through them: MasterStack, Columns, ...
    Q_PROPERTY(QStringList enabledLayouts READ enabledLayouts NOTIFY changed)
    Q_PROPERTY(QStringList floatApps READ floatApps NOTIFY changed)
    // Bumped on every change, for bindings that call layoutFor().
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit Arranging(QObject *parent = nullptr);

    bool running() const { return m_running; }
    bool on() const;
    bool gaps() const;
    void setGaps(bool on);
    QString stripDirection() const;
    void setStripDirection(const QString &direction);
    QStringList enabledLayouts() const;
    QStringList floatApps() const;
    int revision() const { return m_revision; }

    // Every layout there is, in the key's order.
    Q_INVOKABLE QStringList allLayouts() const;
    // "Off" for a desktop arranged by hand.
    Q_INVOKABLE QString layoutFor(const QString &desktopId, const QString &outputName) const;
    Q_INVOKABLE void setLayout(const QString &desktopId, const QString &outputName, const QString &kind);
    // Every desktop on every screen back to arranging by hand.
    Q_INVOKABLE void turnOff();
    Q_INVOKABLE void setLayoutEnabled(const QString &kind, bool enabled);
    Q_INVOKABLE void addFloatApp(const QString &appId);
    Q_INVOKABLE void removeFloatApp(const QString &appId);
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void layoutChanged(const QString &kind);

private:
    void reconfigure();
    void bump();

    bool m_running = false;
    int m_revision = 0;
};
