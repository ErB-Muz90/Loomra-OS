#pragma once

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QQmlParserStatus>
#include <QTimer>
#include <QVariantList>

// libecal's types, kept out of this header: glib's headers have members
// named "signals", which Qt's keyword of that name would break in every
// file that includes this one.
struct _ESourceRegistry;
struct _ECalClient;
struct _ECalClientView;
struct _GCancellable;
struct _GObject;
struct _GAsyncResult;

// A day's events (today unless `day` is set) for the Calendar widget and
// the taskbar clock's calendar, from evolution-data-server's calendar
// service, the one Wild OS Mail's Calendar reads and syncs: the calendars
// ticked in Calendar, with repeating events expanded, the same way
// Calendar's CalendarEngine fetches them. Any change in those calendars,
// and midnight, fetches the day again.
class TodayEvents : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    QML_ELEMENT

    // Calendar (wildos-mail) is installed.
    Q_PROPERTY(bool available READ available CONSTANT)
    // The calendar service answered and every calendar has been read once.
    Q_PROPERTY(bool ready READ ready NOTIFY eventsChanged)
    // Today's events, all-day ones first, then by start: { key, title,
    // allDay, start, end, colour }. start and end are dates.
    Q_PROPERTY(QVariantList events READ events NOTIFY eventsChanged)
    // The day shown; an invalid date (the default) follows today.
    Q_PROPERTY(QDate day READ day WRITE setDay NOTIFY eventsChanged)
    // Only read calendars Calendar has been used with, so that something
    // that is always there (the taskbar clock) doesn't start the calendar
    // service on a PC that has never had a calendar. Set it where it's
    // created; it is read once.
    Q_PROPERTY(bool onlyIfUsed MEMBER m_onlyIfUsed)

public:
    explicit TodayEvents(QObject *parent = nullptr);
    ~TodayEvents() override;

    bool available() const;
    bool ready() const { return m_ready; }
    QVariantList events() const { return m_events; }
    QDate day() const { return m_day; }
    void setDay(const QDate &day);

    void classBegin() override {}
    void componentComplete() override;

    // Calendar at that event, or at today with no key.
    Q_INVOKABLE void open(const QString &key = {}) const;

    struct Instance {
        QString key;
        QString title;
        bool allDay = false;
        QDateTime start;
        QDateTime end;
    };

Q_SIGNALS:
    void eventsChanged();

private:
    static void onRegistryReady(struct _GObject *, struct _GAsyncResult *result, void *data);
    static void onSourcesChanged(struct _ESourceRegistry *, void *, void *data);
    static void onClientConnected(struct _GObject *, struct _GAsyncResult *result, void *data);
    static void onViewReady(struct _GObject *object, struct _GAsyncResult *result, void *data);
    static void onViewObjects(struct _ECalClientView *, void *, void *data);

    void rebuild();
    void dropClient(const QString &uid);
    void startView(const QString &uid);
    void fetch();
    void flatten();
    void armMidnight();
    void newDay();
    void showDay(const QDate &day);
    static bool calendarUsed();

    struct _GCancellable *m_cancel = nullptr;
    struct _ESourceRegistry *m_registry = nullptr;
    // A null client is still connecting.
    QHash<QString, struct _ECalClient *> m_clients;
    QHash<QString, struct _ECalClientView *> m_views;
    QHash<QString, QString> m_colours;
    QHash<QString, QList<Instance>> m_perCalendar;
    QVariantList m_events;
    QDate m_day;
    int m_generation = 0;
    int m_waiting = 0;
    bool m_ready = false;
    bool m_followToday = true;
    bool m_onlyIfUsed = false;
    bool m_started = false;
    QTimer m_refetch;
    QTimer m_midnight;
};
