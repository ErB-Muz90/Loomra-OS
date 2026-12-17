#include "suntimes.h"

#include <QRegularExpression>
#include <QStringList>

#include <cmath>

namespace SunTimes
{

QDateTime transitionStart(const QDateTime &when, const QTimeZone &zone, double latitude, double longitude, bool morning)
{
    // KWin's own sums (from https://aa.quae.nl/en/reken/zonpositie.html),
    // kept as they are there so both land on the same minute.
    const double rad = M_PI / 180.;
    const double obliquity = 23.4397;
    const double lw = -longitude;
    const double day = when.toUTC().date().toJulianDay();
    const double j2000 = 2451545.;

    auto mod360 = [](double n) { return std::fmod(n, 360.); };
    auto sin = [rad](double a) { return std::sin(a * rad); };
    auto cos = [rad](double a) { return std::cos(a * rad); };
    auto asin = [rad](double v) { return std::asin(v) / rad; };
    auto acos = [rad](double v) { return std::acos(v) / rad; };
    auto anomaly = [&](double d) { return mod360(357.5291 + 0.98560028 * (d - j2000)); };
    auto center = [&](double m) { return 1.9148 * sin(m) + 0.02 * sin(2 * m) + 0.0003 * sin(3 * m); };
    auto meanLongitude = [](double m) { return m + 282.9372; };
    auto declination = [&](double d) {
        const double m = anomaly(d);
        return mod360(asin(sin(obliquity) * sin(meanLongitude(m) + center(m))));
    };
    auto hourAngle = [&](double d, double angle) {
        const double decl = declination(d);
        double h = mod360(acos((sin(angle) - sin(latitude) * sin(decl)) / (cos(latitude) * cos(decl))));
        return h > 180. ? h - 360. : h;
    };

    const double meanSolar = day - j2000 - 0.0009 - lw / 360.;
    const double estimate = day + std::llround(meanSolar) - meanSolar;
    const double m = anomaly(estimate);
    const double noon = estimate + 0.0053 * sin(m) - 0.0068 * sin(2 * meanLongitude(m));

    // Morning starts at civil twilight (-6), evening with the sun 2 up.
    const double start = 0.5 + (morning ? noon - hourAngle(noon, -6.) / 360. : noon + hourAngle(noon, 2.) / 360.);
    if (std::isnan(start)) {
        return {};
    }
    const QTime utc = QTime::fromMSecsSinceStartOfDay(int((start - std::floor(start)) * 86400000.));
    const QDate date = when.toTimeZone(zone).date();
    return QDateTime(date, utc.addSecs(zone.offsetFromUtc(when)), zone);
}

static bool parseCoordinate(const QString &text, int degreeDigits, double *out)
{
    // +DDMM, +DDMMSS (or DDD for longitude).
    const int len = text.size() - 1;
    if (len != degreeDigits + 2 && len != degreeDigits + 4) {
        return false;
    }
    bool ok1, ok2, ok3 = true;
    const double degrees = text.mid(1, degreeDigits).toInt(&ok1);
    const double minutes = text.mid(1 + degreeDigits, 2).toInt(&ok2);
    const double seconds = len == degreeDigits + 4 ? text.mid(3 + degreeDigits, 2).toInt(&ok3) : 0;
    if (!ok1 || !ok2 || !ok3) {
        return false;
    }
    const double value = degrees + minutes / 60. + seconds / 3600.;
    *out = text.startsWith(QLatin1Char('-')) ? -value : value;
    return true;
}

Place zonePlace(const QString &tab, const QString &zoneId)
{
    static const QRegularExpression split(QStringLiteral("^([+-]\\d+)([+-]\\d+)$"));
    const QStringList lines = tab.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 3 || fields.at(2).trimmed() != zoneId) {
            continue;
        }
        const auto match = split.match(fields.at(1).trimmed());
        Place place;
        if (match.hasMatch() && parseCoordinate(match.captured(1), 2, &place.latitude)
            && parseCoordinate(match.captured(2), 3, &place.longitude)) {
            place.found = true;
            return place;
        }
    }
    return {};
}

}
