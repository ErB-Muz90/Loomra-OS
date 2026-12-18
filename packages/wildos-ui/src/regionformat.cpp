#include "regionformat.h"

#include <KConfigGroup>
#include <KSharedConfig>

namespace
{
KSharedConfig::Ptr formatsConfig()
{
    return KSharedConfig::openConfig(QStringLiteral("plasma-localerc"), KConfig::NoGlobals);
}
}

RegionFormat::RegionFormat(QObject *parent)
    : QObject(parent)
{
    // Settings writes with KConfig::Notify, which the watcher hears. The
    // sign-in screen runs as the sddm user, who has no plasma-localerc, so
    // it follows its own environment.
    m_watcher = KConfigWatcher::create(formatsConfig());
    if (m_watcher) {
        connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("Formats")) {
                read();
            }
        });
    }
    read();
}

void RegionFormat::read()
{
    formatsConfig()->reparseConfiguration();
    const QString time = locale(QStringLiteral("LC_TIME"));
    const QString numeric = locale(QStringLiteral("LC_NUMERIC"));
    const QString measurement = locale(QStringLiteral("LC_MEASUREMENT"));
    if (time != m_time || numeric != m_numeric || measurement != m_measurement) {
        m_time = time;
        m_numeric = numeric;
        m_measurement = measurement;
        Q_EMIT changed();
    }
}

QString RegionFormat::locale(const QString &category)
{
    const KConfigGroup formats(formatsConfig(), QStringLiteral("Formats"));
    const QString chosen = pick(qEnvironmentVariable("LC_ALL"), formats.readEntry(category, QString()), qEnvironmentVariable(category.toLatin1().constData()),
                                formats.readEntry("LANG", QString()), qEnvironmentVariable("LANG"));
    return chosen.isEmpty() ? QLocale::system().name() : chosen;
}

QString RegionFormat::pick(const QString &envAll, const QString &configured, const QString &session, const QString &configuredLang,
                           const QString &sessionLang)
{
    for (const QString &value : {envAll, configured, session, configuredLang, sessionLang}) {
        const QString locale = name(value);
        if (!locale.isEmpty()) {
            return locale;
        }
    }
    return {};
}

QString RegionFormat::name(const QString &locale)
{
    const QString bare = locale.trimmed().section(QLatin1Char('@'), 0, 0).section(QLatin1Char('.'), 0, 0);
    return bare == QLatin1String("POSIX") ? QStringLiteral("C") : bare;
}

QLocale::MeasurementSystem RegionFormat::systemFor(const QString &locale)
{
    const QString bare = name(locale);
    return bare.isEmpty() || bare == QLatin1String("C") ? QLocale::MetricSystem : QLocale(bare).measurementSystem();
}
