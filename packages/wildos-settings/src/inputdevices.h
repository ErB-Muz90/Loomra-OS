#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

// Mice, touchpads, touchscreens and pen tablets as KWin sees them, over
// its InputDevice D-Bus interface, which is what the KDE mouse, touchpad,
// touchscreen and tablet modules use on Wayland. KWin applies a change at
// once and saves it for that device in kcminputrc.
class InputDevices : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QVariantList mice READ mice NOTIFY changed)
    Q_PROPERTY(QVariantList touchpads READ touchpads NOTIFY changed)
    Q_PROPERTY(QVariantList touchscreens READ touchscreens NOTIFY changed)
    Q_PROPERTY(QVariantList pens READ pens NOTIFY changed)
    // The primary button choice for every mouse and touchpad, as Windows has
    // one: true when the right button is the primary one.
    Q_PROPERTY(bool leftHanded READ leftHanded NOTIFY changed)
    // Milliseconds two clicks may be apart and still count as a double-click.
    Q_PROPERTY(int doubleClickInterval READ doubleClickInterval NOTIFY changed)
    // Click items as follows, from Windows' Folder Options: KDE's own
    // kdeglobals [KDE] SingleClick, which Files, the desktop, file dialogs
    // and KDE apps follow; off (double-click to open) unless chosen.
    Q_PROPERTY(bool singleClick READ singleClick NOTIFY changed)
    // With one click to open, whether names are underlined "always" or only
    // while pointed at, "hover" (Files' wildosfilesrc, which the desktop
    // reads too).
    Q_PROPERTY(QString underlineTitles READ underlineTitles NOTIFY changed)

public:
    explicit InputDevices(QObject *parent = nullptr);

    QVariantList mice() const { return m_mice; }
    QVariantList touchpads() const { return m_touchpads; }
    QVariantList touchscreens() const { return m_touchscreens; }
    QVariantList pens() const { return m_pens; }
    bool leftHanded() const;
    int doubleClickInterval() const;
    bool singleClick() const;
    QString underlineTitles() const;

    Q_INVOKABLE void reload();
    // Sets one property, such as "leftHanded" or "pointerAcceleration", on
    // every device of the kind ("mouse" or "touchpad"), as Windows has one
    // setting for all mice.
    Q_INVOKABLE void set(const QString &kind, const QString &property, const QVariant &value);
    // Sets one property, such as "outputName" or "enabled", on a single
    // device by its sysName, as touchscreens and pens are set one by one.
    Q_INVOKABLE void setDevice(const QString &sysName, const QString &property, const QVariant &value);
    // Saved as KWin's default for every pointer and touchpad, so one plugged
    // in later takes it too, and applied to those there now.
    Q_INVOKABLE void setLeftHanded(bool on);
    // Pointer speed for every mouse, from -1 (slowest) to 1. Saved as KWin's
    // default for pointers, so a mouse plugged in later takes it, and set on
    // every mouse there now that has a speed to set.
    Q_INVOKABLE void setPointerSpeed(double speed);
    Q_INVOKABLE void setDoubleClickInterval(int milliseconds);
    Q_INVOKABLE void setSingleClick(bool on);
    Q_INVOKABLE void setUnderlineTitles(const QString &when);

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void onDevicesChanged();

private:
    QVariantList m_mice;
    QVariantList m_touchpads;
    QVariantList m_touchscreens;
    QVariantList m_pens;
};
