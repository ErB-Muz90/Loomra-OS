#include "nightschedule.h"
#include "suntimes.h"

#include <QFile>
#include <QTimeZone>

QVariantMap NightSchedule::zonePlace() const
{
    const QString id = QString::fromUtf8(QTimeZone::systemTimeZoneId());
    for (const char *path : {"/usr/share/zoneinfo/zone1970.tab", "/usr/share/zoneinfo/zone.tab"}) {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const SunTimes::Place place = SunTimes::zonePlace(QString::fromUtf8(file.readAll()), id);
        if (place.found) {
            QString name = id.section(QLatin1Char('/'), -1);
            name.replace(QLatin1Char('_'), QLatin1Char(' '));
            return {{QStringLiteral("latitude"), place.latitude},
                    {QStringLiteral("longitude"), place.longitude},
                    {QStringLiteral("place"), name}};
        }
    }
    return {};
}

QVariantMap NightSchedule::today(double latitude, double longitude) const
{
    QVariantMap times;
    if (latitude < -90 || latitude > 90 || longitude < -180 || longitude > 180) {
        return times;
    }
    const QDateTime now = QDateTime::currentDateTime();
    const QTimeZone zone = QTimeZone::systemTimeZone();
    const QDateTime on = SunTimes::transitionStart(now, zone, latitude, longitude, false);
    const QDateTime off = SunTimes::transitionStart(now, zone, latitude, longitude, true);
    if (on.isValid()) {
        times.insert(QStringLiteral("on"), on);
    }
    if (off.isValid()) {
        times.insert(QStringLiteral("off"), off);
    }
    return times;
}
