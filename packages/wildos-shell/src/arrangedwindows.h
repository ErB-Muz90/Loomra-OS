#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>

// The layout of the desktop in use on one screen (Settings > Multitasking >
// Arrange windows), for the taskbar's arrange button and Quick Settings'
// tile. wildos-shell's wildos_tiling KWin plugin does the arranging and
// answers on org.kde.KWin /Tiling; until KWin has loaded it, running is
// false and the layout reads "Off".
class ArrangedWindows : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // The screen (QScreen::name, KWin's output name) whose desktop this
    // follows; empty follows the screen KWin has active.
    Q_PROPERTY(QString screenName READ screenName WRITE setScreenName NOTIFY screenNameChanged)
    // MasterStack, Columns, CenterTile, Stacked, Monocle, AutoGrid or Off.
    Q_PROPERTY(QString layout READ layout NOTIFY changed)
    Q_PROPERTY(bool arranged READ arranged NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString desktopName READ desktopName NOTIFY changed)

public:
    explicit ArrangedWindows(QObject *parent = nullptr);

    QString screenName() const { return m_screenName; }
    void setScreenName(const QString &name);
    QString layout() const { return m_layout; }
    bool arranged() const { return m_layout != QLatin1String("Off"); }
    bool running() const { return m_running; }
    QString desktopName() const { return m_desktopName; }

    // Every layout, in the order Windows key + Shift + Space steps through.
    Q_INVOKABLE QStringList layouts() const;
    // A layout name, "Off" to arrange by hand, or "Resume" for the layout
    // this desktop had last.
    Q_INVOKABLE void setLayout(const QString &kind);

Q_SIGNALS:
    void screenNameChanged();
    void changed();

private Q_SLOTS:
    void update();

private:
    QString m_screenName;
    QString m_layout = QStringLiteral("Off");
    QString m_desktopId;
    QString m_desktopName;
    bool m_running = false;
};
