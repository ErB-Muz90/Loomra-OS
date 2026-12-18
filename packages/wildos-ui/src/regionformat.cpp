#include "regionformat.h"

#include "regionlocale.h"

#include <KConfigGroup>
#include <KSharedConfig>

RegionFormat::RegionFormat(QObject *parent)
    : QObject(parent)
{
    // Settings writes with KConfig::Notify, which the watcher hears. The
    // sign-in screen runs as the sddm user, who has no plasma-localerc, so
    // it follows its own environment.
    m_watcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("plasma-localerc"), KConfig::NoGlobals));
    if (m_watcher) {
        connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("Formats")) {
                read();
            }
        });
    }
    read();
}

bool RegionFormat::fahrenheit() const
{
    return RegionLocale::systemFor(m_measurement) == QLocale::ImperialUSSystem;
}

void RegionFormat::read()
{
    const QString time = RegionLocale::category(QStringLiteral("LC_TIME"));
    const QString numeric = RegionLocale::category(QStringLiteral("LC_NUMERIC"));
    const QString monetary = RegionLocale::category(QStringLiteral("LC_MONETARY"));
    const QString measurement = RegionLocale::category(QStringLiteral("LC_MEASUREMENT"));
    if (time == m_time && numeric == m_numeric && monetary == m_monetary && measurement == m_measurement) {
        return;
    }
    const bool first = m_time.isEmpty();
    m_time = time;
    m_numeric = numeric;
    m_monetary = monetary;
    m_measurement = measurement;
    // The taskbar starts every app opened from Start, and each app the
    // files and links opened from it, so the new formats go to them too.
    if (!first) {
        RegionLocale::applyToEnvironment();
    }
    Q_EMIT changed();
}
