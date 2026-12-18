#pragma once

#include <KConfigWatcher>

#include <QLocale>
#include <QObject>
#include <QQmlEngine>
#include <QString>

// The regional formats chosen in Settings > Time and language > Language and
// region, part by part, for every Wild OS date, time, number and reading
// drawn in QML. Qt.locale() takes them from the environment the session got
// at sign-in, so a change in Settings reached the taskbar clock and the
// Weather only after signing out and back in. Settings writes each part to
// plasma-localerc [Formats], which is read here and followed as it changes:
//
//     Qt.locale(UI.RegionFormat.time).dateFormat(Locale.ShortFormat)
//
// Each part is a locale name such as "en_US", ready for Qt.locale().
class RegionFormat : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Dates, times and the first day of the week (LC_TIME).
    Q_PROPERTY(QString time READ time NOTIFY changed)
    // Decimal point and thousands separator (LC_NUMERIC).
    Q_PROPERTY(QString numeric READ numeric NOTIFY changed)
    // Metric or imperial (LC_MEASUREMENT).
    Q_PROPERTY(QString measurement READ measurement NOTIFY changed)
    // Temperatures in Fahrenheit: the US measurement system only. The UK's
    // imperial system keeps Celsius, as UK forecasts do.
    Q_PROPERTY(bool fahrenheit READ fahrenheit NOTIFY changed)

public:
    explicit RegionFormat(QObject *parent = nullptr);

    QString time() const { return m_time; }
    QString numeric() const { return m_numeric; }
    QString measurement() const { return m_measurement; }
    bool fahrenheit() const { return systemFor(m_measurement) == QLocale::ImperialUSSystem; }

    // The locale a part (LC_TIME and so on) follows, as glibc ranks them:
    // LC_ALL, then the part's own variable, then LANG. A value in
    // plasma-localerc goes before the session's, as startplasma exports it
    // at sign-in, so it is the same or newer. Read now, for C++ callers.
    static QString locale(const QString &category);
    // The ranking itself, given each value; the first one set wins.
    static QString pick(const QString &envAll, const QString &configured, const QString &session, const QString &configuredLang,
                        const QString &sessionLang);
    // "en_US.UTF-8" and "en_US.utf8@euro" are "en_US" to Qt.
    static QString name(const QString &locale);
    static QLocale::MeasurementSystem systemFor(const QString &locale);

Q_SIGNALS:
    void changed();

private:
    friend class RegionFormatTest;
    void read();

    KConfigWatcher::Ptr m_watcher;
    QString m_time;
    QString m_numeric;
    QString m_measurement;
};
