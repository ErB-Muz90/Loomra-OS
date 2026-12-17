#pragma once

#include <QDateTime>
#include <QString>
#include <QTimeZone>

// Night light's "Sunset to sunrise" hours, worked out the way KWin's night
// light does (kwin src/plugins/nightlight/suncalc.cpp, 6.3), so the times
// Settings shows are the times the screen changes.
namespace SunTimes
{
// When the evening change starts (the sun 2 degrees above the horizon) or
// the morning one (civil twilight) on the day of `when`, in `zone`. Invalid
// where the sun does not set or rise that day.
QDateTime transitionStart(const QDateTime &when, const QTimeZone &zone, double latitude, double longitude, bool morning);

struct Place {
    bool found = false;
    double latitude = 0;
    double longitude = 0;
};

// The time zone's city from tzdata's zone1970.tab or zone.tab text, whose
// coordinates are ISO 6709 (+DDMM-DDDMM, or with seconds).
Place zonePlace(const QString &tab, const QString &zoneId);
}
