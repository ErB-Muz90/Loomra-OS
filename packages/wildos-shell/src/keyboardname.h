#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

// The name the switch pop-up shows for the keyboard Win+Space just chose.
// KWin knows only the layout underneath, so a Vietnamese keyboard, which is
// a US layout with Lotus on top (kxkbrc [Layout] WildOSInputMethods, which
// Settings writes beside LayoutList), would read "English (US)", or nothing
// at all when two layouts are the same. It follows KWin's own switch
// signal, because the words KWin sends can be the same for two layouts and
// would not tell the pop-up anything changed.
//
// The taskbar's input indicator uses the same names: layouts lists every
// keyboard and typing method in KWin's order, each with its full name, a
// three letter language (ENG, VIE) and the country under it (UK, VN) as
// Windows 11 shows them, and choose switches to one.
class KeyboardName : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(QVariantList layouts READ layouts NOTIFY layoutsChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)

public:
    explicit KeyboardName(QObject *parent = nullptr);

    QString name() const { return m_name; }
    QVariantList layouts() const { return m_layouts; }
    int current() const { return m_current; }

    Q_INVOKABLE void choose(int index);

Q_SIGNALS:
    void nameChanged();
    void layoutsChanged();
    void currentChanged();

private Q_SLOTS:
    void update();

private:
    struct Xkb {
        QString language;
        QString country;
    };
    Xkb xkb(const QString &layout, const QString &variant);

    QString m_name;
    QVariantList m_layouts;
    int m_current = -1;
    QHash<QString, Xkb> m_xkb;
    bool m_xkbRead = false;
};
