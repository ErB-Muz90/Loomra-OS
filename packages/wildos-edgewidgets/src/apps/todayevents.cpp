// glib first: its headers have members named "signals", which Qt turns into
// a keyword once a Qt header is in.
#include <libecal/libecal.h>

#include "todayevents.h"

#include <QCoreApplication>
#include <QDir>
#include <QMap>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimeZone>

#include <algorithm>
#include <memory>

namespace
{
const QChar sep(0x1f);

QString str(const gchar *s)
{
    return s ? QString::fromUtf8(s) : QString();
}

QString takeStr(gchar *s)
{
    const QString out = str(s);
    g_free(s);
    return out;
}

QString isoUtc(const QDateTime &t)
{
    return t.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
}

// What each async call carries: the object, which may be gone by the time
// the calendar service answers, and the calendar it was about.
struct Pending {
    QPointer<TodayEvents> self;
    QString uid;
};

ICalTimezone *localZone()
{
    ICalTimezone *z = i_cal_timezone_get_builtin_timezone(QTimeZone::systemTimeZoneId().constData());
    return z ? z : i_cal_timezone_get_utc_timezone();
}

QDateTime toDateTime(ICalTime *time)
{
    if (!time) {
        return {};
    }
    if (i_cal_time_is_date(time)) {
        return QDateTime(QDate(i_cal_time_get_year(time), i_cal_time_get_month(time), i_cal_time_get_day(time)), QTime(0, 0));
    }
    ICalTimezone *z = i_cal_time_get_timezone(time);
    return QDateTime::fromSecsSinceEpoch(qint64(i_cal_time_as_timet_with_zone(time, z ? z : localZone())));
}

struct FetchContext {
    QString calendarUid;
    QList<TodayEvents::Instance> out;
    QSet<QDate> marked;
};

gboolean addInstance(ICalComponent *icomp, ICalTime *start, ICalTime *end, gpointer data, GCancellable *, GError **)
{
    auto *context = static_cast<FetchContext *>(data);
    TodayEvents::Instance i;
    const QString uid = str(i_cal_component_get_uid(icomp));
    const QString rid = takeStr(e_cal_util_component_get_recurid_as_string(icomp));
    // Calendar's own key for an event (CalendarEngine keyOf), which its
    // --event option opens.
    i.key = context->calendarUid + sep + uid + sep + rid;
    i.title = str(i_cal_component_get_summary(icomp));
    i.allDay = i_cal_time_is_date(start);
    i.start = toDateTime(start);
    i.end = toDateTime(end);
    if (!i.end.isValid() || i.end <= i.start) {
        i.end = i.allDay ? i.start.addDays(1) : i.start;
    }
    context->out << i;
    return TRUE;
}
}

TodayEvents::TodayEvents(QObject *parent)
    : QObject(parent)
    , m_day(QDate::currentDate())
{
    m_refetch.setSingleShot(true);
    // Several changes arrive together when a calendar syncs.
    m_refetch.setInterval(300);
    connect(&m_refetch, &QTimer::timeout, this, &TodayEvents::fetch);
    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, &TodayEvents::newDay);
    armMidnight();
    // The grid's first day and length arrive one after the other.
    m_rangeMoved.setSingleShot(true);
    m_rangeMoved.setInterval(0);
    connect(&m_rangeMoved, &QTimer::timeout, this, &TodayEvents::rangeMoved);
}

void TodayEvents::setMarkFrom(const QDate &from)
{
    if (from != m_markFrom) {
        m_markFrom = from;
        m_rangeMoved.start();
    }
}

void TodayEvents::setMarkDays(int days)
{
    days = std::clamp(days, 0, 62);
    if (days != m_markDays) {
        m_markDays = days;
        m_rangeMoved.start();
    }
}

QDate TodayEvents::rangeStart() const
{
    return m_markDays > 0 && m_markFrom.isValid() ? std::min(m_day, m_markFrom) : m_day;
}

QDate TodayEvents::rangeEnd() const
{
    const QDate after = m_day.addDays(1);
    return m_markDays > 0 && m_markFrom.isValid() ? std::max(after, m_markFrom.addDays(m_markDays)) : after;
}

void TodayEvents::rangeMoved()
{
    // The marks were another range's; none show until this one's are in.
    m_markedPerCalendar.clear();
    buildMarks();
    if (!m_registry) {
        return;
    }
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        startView(it.key());
    }
    fetch();
}

void TodayEvents::buildMarks()
{
    QStringList uids = m_markedPerCalendar.keys();
    uids.sort();
    QMap<QDate, QStringList> colours;
    for (const QString &uid : std::as_const(uids)) {
        const QString colour = m_colours.value(uid);
        for (const QDate &d : m_markedPerCalendar.value(uid)) {
            QStringList &list = colours[d];
            if (list.size() < 3 && !list.contains(colour)) {
                list << colour;
            }
        }
    }
    QVariantMap marks;
    for (auto it = colours.cbegin(); it != colours.cend(); ++it) {
        marks.insert(it.key().toString(Qt::ISODate), it.value());
    }
    if (marks != m_marks) {
        m_marks = marks;
        Q_EMIT marksChanged();
    }
}

void TodayEvents::componentComplete()
{
    if (m_started) {
        return;
    }
    m_started = true;
    if (!available() || (m_onlyIfUsed && !calendarUsed())) {
        // Nothing to wait for: there is nothing on the day.
        m_ready = true;
        Q_EMIT eventsChanged();
        return;
    }
    m_cancel = g_cancellable_new();
    // Starts the calendar service on the session bus if it isn't running.
    e_source_registry_new(m_cancel, &TodayEvents::onRegistryReady, new Pending{this, {}});
}

// An account or calendar added in Calendar leaves a .source file (the
// service writes system-proxy.source by itself the first time it runs);
// events in the calendar every PC has are kept in its calendar.ics.
bool TodayEvents::calendarUsed()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QStringList sources = QDir(config + QStringLiteral("/evolution/sources")).entryList({QStringLiteral("*.source")}, QDir::Files);
    if (std::any_of(sources.cbegin(), sources.cend(), [](const QString &name) {
            return name != QLatin1String("system-proxy.source");
        })) {
        return true;
    }
    QFile ics(data + QStringLiteral("/evolution/calendar/system/calendar.ics"));
    return ics.open(QIODevice::ReadOnly) && ics.readAll().contains("BEGIN:VEVENT");
}

void TodayEvents::setDay(const QDate &day)
{
    m_followToday = !day.isValid() || day == QDate::currentDate();
    showDay(day.isValid() ? day : QDate::currentDate());
}

void TodayEvents::showDay(const QDate &day)
{
    if (day == m_day) {
        return;
    }
    m_day = day;
    // What was fetched is another day's; nothing shows until this one's
    // are in, rather than the wrong day's for a moment.
    m_perCalendar.clear();
    m_events.clear();
    if (!m_registry) {
        // Set before the calendar service answered: the first fetch takes
        // this day.
        return;
    }
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        startView(it.key());
    }
    fetch();
}

TodayEvents::~TodayEvents()
{
    if (m_cancel) {
        g_cancellable_cancel(m_cancel);
    }
    for (ECalClientView *view : std::as_const(m_views)) {
        g_signal_handlers_disconnect_by_data(view, this);
        e_cal_client_view_stop(view, nullptr);
        g_object_unref(view);
    }
    for (ECalClient *client : std::as_const(m_clients)) {
        if (client) {
            g_object_unref(client);
        }
    }
    if (m_registry) {
        g_signal_handlers_disconnect_by_data(m_registry, this);
        g_object_unref(m_registry);
    }
    g_clear_object(&m_cancel);
}

bool TodayEvents::available() const
{
    return !QStandardPaths::findExecutable(QStringLiteral("wildos-calendar")).isEmpty();
}

void TodayEvents::open(const QString &key) const
{
    QStringList arguments;
    if (!key.isEmpty()) {
        arguments << QStringLiteral("--event") << key << QStringLiteral("--day") << m_day.toString(Qt::ISODate);
    }
    QProcess::startDetached(QStringLiteral("wildos-calendar"), arguments);
}

void TodayEvents::onRegistryReady(GObject *, GAsyncResult *result, void *data)
{
    std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
    GError *error = nullptr;
    ESourceRegistry *registry = e_source_registry_new_finish(result, &error);
    g_clear_error(&error);
    TodayEvents *self = pending->self.data();
    if (!registry) {
        if (self) {
            // Nothing to wait for: the widget says there is nothing today
            // rather than waiting for ever.
            self->m_ready = true;
            Q_EMIT self->eventsChanged();
        }
        return;
    }
    if (!self) {
        g_object_unref(registry);
        return;
    }
    self->m_registry = registry;
    for (const char *signal : {"source-added", "source-removed", "source-changed", "source-enabled", "source-disabled"}) {
        g_signal_connect(registry, signal, G_CALLBACK(&TodayEvents::onSourcesChanged), self);
    }
    self->rebuild();
}

void TodayEvents::onSourcesChanged(ESourceRegistry *, void *, void *data)
{
    // Several arrive at once when an account's calendars are found.
    QMetaObject::invokeMethod(static_cast<TodayEvents *>(data), &TodayEvents::rebuild, Qt::QueuedConnection);
}

void TodayEvents::rebuild()
{
    if (!m_registry) {
        return;
    }
    QSet<QString> present;
    GList *sources = e_source_registry_list_enabled(m_registry, E_SOURCE_EXTENSION_CALENDAR);
    for (GList *l = sources; l; l = l->next) {
        auto *source = E_SOURCE(l->data);
        auto *backend = E_SOURCE_BACKEND(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
        // Calendar never offers the weather calendar (it needs GNOME's
        // location services), so neither does the widget.
        if (str(e_source_backend_get_backend_name(backend)) == QLatin1String("weather")) {
            continue;
        }
        // Only the calendars ticked in Calendar's list, as Calendar shows.
        auto *selectable = E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
        if (!e_source_selectable_get_selected(selectable)) {
            continue;
        }
        const QString uid = str(e_source_get_uid(source));
        present.insert(uid);
        m_colours.insert(uid, takeStr(e_source_selectable_dup_color(selectable)));
        if (!m_clients.contains(uid)) {
            m_clients.insert(uid, nullptr);
            ++m_waiting;
            e_cal_client_connect(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS, 30, m_cancel,
                                 &TodayEvents::onClientConnected, new Pending{this, uid});
        }
    }
    g_list_free_full(sources, g_object_unref);

    const QStringList known = m_clients.keys();
    for (const QString &uid : known) {
        if (!present.contains(uid)) {
            dropClient(uid);
        }
    }
    if (m_waiting == 0) {
        fetch();
    }
}

void TodayEvents::onClientConnected(GObject *, GAsyncResult *result, void *data)
{
    std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
    GError *error = nullptr;
    EClient *client = e_cal_client_connect_finish(result, &error);
    g_clear_error(&error);
    TodayEvents *self = pending->self.data();
    if (!self) {
        g_clear_object(&client);
        return;
    }
    self->m_waiting = std::max(0, self->m_waiting - 1);
    // It couldn't be opened, or was unticked while it was connecting.
    if (!client) {
        self->m_clients.remove(pending->uid);
        self->m_refetch.start();
        return;
    }
    if (!self->m_clients.contains(pending->uid)) {
        g_object_unref(client);
        self->m_refetch.start();
        return;
    }
    auto *cal = E_CAL_CLIENT(client);
    e_cal_client_set_default_timezone(cal, localZone());
    self->m_clients.insert(pending->uid, cal);
    self->startView(pending->uid);
    self->m_refetch.start();
}

void TodayEvents::dropClient(const QString &uid)
{
    if (ECalClientView *view = m_views.take(uid)) {
        g_signal_handlers_disconnect_by_data(view, this);
        e_cal_client_view_stop(view, nullptr);
        g_object_unref(view);
    }
    if (ECalClient *client = m_clients.take(uid)) {
        g_object_unref(client);
    }
    if (m_perCalendar.remove(uid)) {
        flatten();
    }
    if (m_markedPerCalendar.remove(uid)) {
        buildMarks();
    }
}

// Only a sign that something changed today; the events themselves are
// fetched again with repeats expanded.
void TodayEvents::startView(const QString &uid)
{
    ECalClient *client = m_clients.value(uid);
    if (!client) {
        return;
    }
    if (ECalClientView *old = m_views.take(uid)) {
        g_signal_handlers_disconnect_by_data(old, this);
        e_cal_client_view_stop(old, nullptr);
        g_object_unref(old);
    }
    const QDateTime from(rangeStart(), QTime(0, 0));
    const QDateTime to(rangeEnd(), QTime(0, 0));
    const QString sexp = QStringLiteral("(occur-in-time-range? (make-time \"%1\") (make-time \"%2\"))").arg(isoUtc(from), isoUtc(to));
    e_cal_client_get_view(client, sexp.toUtf8().constData(), m_cancel, &TodayEvents::onViewReady,
                          new Pending{this, uid});
}

void TodayEvents::onViewReady(GObject *object, GAsyncResult *result, void *data)
{
    std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
    ECalClientView *view = nullptr;
    GError *error = nullptr;
    if (!e_cal_client_get_view_finish(E_CAL_CLIENT(object), result, &view, &error)) {
        g_clear_error(&error);
        return;
    }
    TodayEvents *self = pending->self.data();
    if (!self || !self->m_clients.value(pending->uid)) {
        g_object_unref(view);
        return;
    }
    if (ECalClientView *old = self->m_views.take(pending->uid)) {
        g_signal_handlers_disconnect_by_data(old, self);
        e_cal_client_view_stop(old, nullptr);
        g_object_unref(old);
    }
    // Only changes matter; the first batch is what the fetch already has.
    e_cal_client_view_set_flags(view, E_CAL_CLIENT_VIEW_FLAGS_NONE, nullptr);
    for (const char *signal : {"objects-added", "objects-modified", "objects-removed"}) {
        g_signal_connect(view, signal, G_CALLBACK(&TodayEvents::onViewObjects), self);
    }
    e_cal_client_view_start(view, nullptr);
    self->m_views.insert(pending->uid, view);
}

void TodayEvents::onViewObjects(ECalClientView *, void *, void *data)
{
    static_cast<TodayEvents *>(data)->m_refetch.start();
}

void TodayEvents::fetch()
{
    const int generation = ++m_generation;
    const QDate day = m_day;
    const QDate first = rangeStart();
    const QDate last = rangeEnd();
    const QDate markFrom = m_markDays > 0 ? m_markFrom : QDate();
    const QDate markTo = m_markDays > 0 ? m_markFrom.addDays(m_markDays) : QDate();
    int asked = 0;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        ECalClient *client = it.value();
        if (!client) {
            continue;
        }
        ++asked;
        const QString uid = it.key();
        g_object_ref(client);
        auto context = std::make_shared<FetchContext>();
        context->calendarUid = uid;
        QPointer<TodayEvents> self(this);
        // Expanding repeats asks the service and can take a moment on a
        // large calendar, so it runs off the main thread, as Calendar does.
        QThreadPool::globalInstance()->start([self, client, context, day, first, last, markFrom, markTo, generation]() {
            const time_t start = QDateTime(first, QTime(0, 0)).toSecsSinceEpoch();
            const time_t end = QDateTime(last, QTime(0, 0)).toSecsSinceEpoch();
            e_cal_client_generate_instances_sync(client, start, end, nullptr, &addInstance, context.get());
            g_object_unref(client);
            // The days each event is on; an event ending at midnight is not
            // on the next day.
            if (markFrom.isValid()) {
                for (const TodayEvents::Instance &i : std::as_const(context->out)) {
                    const QDate on = i.start.date();
                    const QDate off = (i.end > i.start ? i.end.addSecs(-1) : i.end).date();
                    for (QDate d = std::max(on, markFrom); d <= off && d < markTo; d = d.addDays(1)) {
                        context->marked.insert(d);
                    }
                }
            }
            // The service also hands back what only touches the range's
            // ends, such as an all-day event that starts the next morning.
            const QDateTime from(day, QTime(0, 0));
            const QDateTime to(day.addDays(1), QTime(0, 0));
            context->out.removeIf([&](const TodayEvents::Instance &i) {
                return i.start >= to || (i.end <= from && !(i.start == i.end && i.start == from));
            });
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, context, generation]() {
                if (!self || generation != self->m_generation || !self->m_clients.value(context->calendarUid)) {
                    return;
                }
                self->m_perCalendar.insert(context->calendarUid, context->out);
                self->m_markedPerCalendar.insert(context->calendarUid, context->marked);
                self->flatten();
                self->buildMarks();
            }, Qt::QueuedConnection);
        });
    }
    if (asked == 0 && m_waiting == 0) {
        m_perCalendar.clear();
        m_markedPerCalendar.clear();
        flatten();
        buildMarks();
    }
}

void TodayEvents::flatten()
{
    struct Row {
        Instance instance;
        QString colour;
    };
    QList<Row> rows;
    for (auto it = m_perCalendar.cbegin(); it != m_perCalendar.cend(); ++it) {
        for (const Instance &i : it.value()) {
            rows.append({i, m_colours.value(it.key())});
        }
    }
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        if (a.instance.allDay != b.instance.allDay) {
            return a.instance.allDay;
        }
        return a.instance.start != b.instance.start ? a.instance.start < b.instance.start : a.instance.title < b.instance.title;
    });
    QVariantList list;
    for (const Row &row : std::as_const(rows)) {
        list.append(QVariantMap{
            {QStringLiteral("key"), row.instance.key},
            {QStringLiteral("title"), row.instance.title},
            {QStringLiteral("allDay"), row.instance.allDay},
            {QStringLiteral("start"), row.instance.start},
            {QStringLiteral("end"), row.instance.end},
            {QStringLiteral("colour"), row.colour},
        });
    }
    m_events = list;
    m_ready = m_waiting == 0;
    Q_EMIT eventsChanged();
}

void TodayEvents::armMidnight()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime next(now.date().addDays(1), QTime(0, 0, 1));
    m_midnight.start(int(std::clamp<qint64>(now.msecsTo(next), 1000, 24 * 3600 * 1000)));
}

void TodayEvents::newDay()
{
    // The timer can fire early after a suspend; the date decides.
    if (m_followToday && QDate::currentDate() != m_day) {
        showDay(QDate::currentDate());
    }
    armMidnight();
}
