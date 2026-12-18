#include "timeformat.h"

#include "clockformat.h"
#include "regionformat.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QLocale>

TimeFormat::TimeFormat(QObject *parent)
    : QObject(parent)
{
    // The sign-in screen runs as the sddm user, who has no wildosrc, so it
    // keeps the regional format's own clock.
    m_watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("wildosrc")));
    if (m_watcher) {
        connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("Clock")) {
                read();
            }
        });
    }
    // The regional format's clock is the one chosen for dates and times in
    // Settings > Language and region, which can change without signing out.
    m_formatsWatcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasma-localerc"), KConfig::NoGlobals));
    if (m_formatsWatcher) {
        connect(m_formatsWatcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("Formats")) {
                read();
            }
        });
    }
    read();
}

void TimeFormat::read()
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("wildosrc"));
    config->reparseConfiguration();
    const int value = config->group(QStringLiteral("Clock")).readEntry("Hours", 0);
    const int hours = value == 12 || value == 24 ? value : 0;
    KSharedConfig::openConfig(QStringLiteral("plasma-localerc"), KConfig::NoGlobals)->reparseConfiguration();
    const QLocale locale(RegionFormat::locale(QStringLiteral("LC_TIME")));
    if (hours != m_hours || locale != m_locale) {
        m_hours = hours;
        m_locale = locale;
        Q_EMIT changed();
    }
}

QString TimeFormat::shortFormat() const
{
    return ClockFormat::rewrite(m_locale.timeFormat(QLocale::ShortFormat), m_hours);
}

QString TimeFormat::secondsFormat() const
{
    return ClockFormat::withSeconds(shortFormat());
}

QString TimeFormat::withoutMarker(const QDateTime &when) const
{
    return ClockFormat::withoutMarker(m_locale, when.toLocalTime().time(), shortFormat());
}
