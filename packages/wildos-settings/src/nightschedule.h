#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

// Night light's sunset schedule for the Night light page: where the time
// zone's city is, for a starting place when location services are off, and
// today's times for a place.
class NightSchedule : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    using QObject::QObject;

    // { latitude, longitude, place } for the system time zone's city, or
    // empty when tzdata does not list it (UTC, for one).
    Q_INVOKABLE QVariantMap zonePlace() const;
    // { on, off }: when the evening and morning changes start today. A
    // missing one is a day the sun does not set or rise there.
    Q_INVOKABLE QVariantMap today(double latitude, double longitude) const;
};
