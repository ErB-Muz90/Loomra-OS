#include "installs.h"

#include <QClipboard>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <unistd.h>

namespace
{
// A job that ends within this long is a quick one: no card while it runs.
constexpr int quietMs = 1500;
// How long a Done row stays before it closes by itself. Done needs nothing
// from the person, and rows left for them to close piled up one per apt
// run; an app gets longer so there is time to press Open.
constexpr int doneMs = 4000;
constexpr int doneAppMs = 8000;
// The most of an installer's text kept per job; the oldest goes first.
constexpr qsizetype logCap = 512 * 1024;

QString str(const QVariantMap &map, const char *key)
{
    return map.value(QString::fromLatin1(key)).toString();
}
}

InstallsTray::InstallsTray(Installs *installs)
    : QObject(installs)
    , m_installs(installs)
{
}

QString InstallsTray::State()
{
    return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m_installs->trayState())).toJson(QJsonDocument::Compact));
}

void InstallsTray::Show()
{
    m_installs->show();
}

Installs::Installs(QObject *parent)
    : QObject(parent)
    , m_bus(QDBusConnection::systemBus())
{
}

void Installs::watch()
{
    if (m_watching) {
        return;
    }
    m_watching = true;
    const QString service = QString::fromLatin1(serviceName);
    const QString path = QString::fromLatin1(objectPath);
    const QString iface = QString::fromLatin1(interfaceName);
    m_bus.connect(service, path, iface, QStringLiteral("JobAdded"), this, SLOT(onJobAdded(QString, QVariantMap)));
    m_bus.connect(service, path, iface, QStringLiteral("JobChanged"), this, SLOT(onJobChanged(QString, QVariantMap)));
    m_bus.connect(service, path, iface, QStringLiteral("JobRemoved"), this, SLOT(onJobRemoved(QString)));
    m_bus.connect(service, path, iface, QStringLiteral("LogLine"), this, SLOT(onLogLine(QString, QString)));

    // The service starts when an install does and leaves once the PC has
    // been quiet for a minute. Each time it comes up its jobs are read
    // again; when it goes, whatever it was still running has ended with it.
    auto *watcher = new QDBusServiceWatcher(service, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Installs::readJobs);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        for (Job &job : m_jobs) {
            job.removed = true;
        }
        tidy();
        changed();
    });
    readJobs();

    m_tray = new InstallsTray(this);
    QDBusConnection::sessionBus().registerObject(QString::fromLatin1(InstallsTray::objectPath), m_tray, QDBusConnection::ExportScriptableSlots);
}

QDBusMessage Installs::call(const QString &method) const
{
    return QDBusMessage::createMethodCall(QString::fromLatin1(serviceName), QString::fromLatin1(objectPath), QString::fromLatin1(interfaceName), method);
}

void Installs::readJobs()
{
    QDBusMessage message = call(QStringLiteral("Jobs"));
    // Asking must not start the service: at sign-in nothing is installing.
    message.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        const QDBusMessage reply = self->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            return;
        }
        QMap<QString, QVariantMap> all;
        reply.arguments().constFirst().value<QDBusArgument>() >> all;
        for (auto it = all.cbegin(); it != all.cend(); ++it) {
            const QVariantMap props = normalise(it.value());
            if (!ours(props)) {
                continue;
            }
            if (Job *job = find(it.key())) {
                const QString before = str(job->props, "state");
                job->props.insert(props);
                job->removed = false;
                if (str(job->props, "state") != before) {
                    stateChanged(*job, before);
                }
                continue;
            }
            // Already under way when this session started or the service
            // came back: no quiet moment to wait for. One that finished
            // before is old news.
            const QString state = str(props, "state");
            if (finished(state)) {
                continue;
            }
            Job job;
            job.id = it.key();
            job.props = props;
            job.announced = true;
            m_jobs.append(job);
        }
        changed();
    });
}

QVariantMap Installs::normalise(const QVariantMap &props)
{
    QVariantMap out = props;
    // stages a(ss) arrives still packed inside its variant.
    const QVariant stages = props.value(QStringLiteral("stages"));
    if (stages.metaType() == QMetaType::fromType<QDBusArgument>()) {
        QVariantList list;
        const QDBusArgument arg = stages.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QString title;
            QString state;
            arg.beginStructure();
            arg >> title >> state;
            arg.endStructure();
            list.append(QVariantMap{{QStringLiteral("title"), title}, {QStringLiteral("state"), state}});
        }
        arg.endArray();
        out.insert(QStringLiteral("stages"), list);
    }
    return out;
}

bool Installs::finished(const QString &state)
{
    return state == QLatin1String("done") || state == QLatin1String("failed");
}

bool Installs::waiting(const QString &state)
{
    return state == QLatin1String("waiting-input") || state == QLatin1String("waiting-password");
}

bool Installs::ours(const QVariantMap &props) const
{
    if (!props.contains(QStringLiteral("owner"))) {
        return true;
    }
    const uint owner = props.value(QStringLiteral("owner")).toUInt();
    return owner == 0 || owner == getuid();
}

Installs::Job *Installs::find(const QString &id)
{
    for (Job &job : m_jobs) {
        if (job.id == id) {
            return &job;
        }
    }
    return nullptr;
}

const Installs::Job *Installs::find(const QString &id) const
{
    for (const Job &job : m_jobs) {
        if (job.id == id) {
            return &job;
        }
    }
    return nullptr;
}

QList<const Installs::Job *> Installs::cardJobs() const
{
    QList<const Job *> list;
    for (const Job &job : m_jobs) {
        if (job.announced && !job.closed) {
            list.append(&job);
        }
    }
    return list;
}

const Installs::Job *Installs::currentJob() const
{
    // What needs the person first, then what is running, then what waits.
    const QList<const Job *> list = cardJobs();
    auto rank = [](const QString &state) {
        if (waiting(state)) {
            return 0;
        }
        if (state == QLatin1String("queued")) {
            return 2;
        }
        return finished(state) ? 3 : 1;
    };
    const Job *best = nullptr;
    for (const Job *job : list) {
        if (!best || rank(str(job->props, "state")) < rank(str(best->props, "state"))) {
            best = job;
        }
    }
    return best;
}

QVariantList Installs::jobs() const
{
    QVariantList list;
    for (const Job *job : cardJobs()) {
        QVariantMap map = job->props;
        map.insert(QStringLiteral("id"), job->id);
        const QString behind = str(job->props, "queuedBehind");
        if (!behind.isEmpty()) {
            if (const Job *other = find(behind)) {
                map.insert(QStringLiteral("behindApp"), str(other->props, "app"));
            }
        }
        list.append(map);
    }
    return list;
}

QString Installs::current() const
{
    const Job *job = currentJob();
    return job ? job->id : QString();
}

bool Installs::shown() const
{
    return !m_hidden && !cardJobs().isEmpty();
}

QString Installs::log() const
{
    const Job *job = currentJob();
    return job ? job->log : QString();
}

bool Installs::inTray() const
{
    if (!m_hidden) {
        return false;
    }
    for (const Job *job : cardJobs()) {
        if (!finished(str(job->props, "state"))) {
            return true;
        }
    }
    return false;
}

QVariantMap Installs::trayState() const
{
    const Job *job = currentJob();
    if (!inTray() || !job) {
        return {{QStringLiteral("shown"), false}};
    }
    return {
        {QStringLiteral("shown"), true},
        {QStringLiteral("app"), str(job->props, "app")},
        {QStringLiteral("state"), str(job->props, "state")},
        {QStringLiteral("progress"), job->props.value(QStringLiteral("progress"), -1.0).toDouble()},
        {QStringLiteral("right"), str(job->props, "right")},
        {QStringLiteral("count"), int(cardJobs().size())},
    };
}

void Installs::onJobAdded(const QString &id, const QVariantMap &raw)
{
    const QVariantMap props = normalise(raw);
    if (!ours(props)) {
        return;
    }
    if (Job *job = find(id)) {
        const QString before = str(job->props, "state");
        job->props.insert(props);
        job->removed = false;
        if (str(job->props, "state") != before) {
            stateChanged(*job, before);
        }
        changed();
        return;
    }
    Job job;
    job.id = id;
    job.props = props;
    m_jobs.append(job);
    const QString state = str(props, "state");
    if (finished(state) || waiting(state)) {
        stateChanged(m_jobs.last(), QString());
    } else {
        QTimer::singleShot(quietMs, this, [this, id] {
            announce(id);
        });
    }
    changed();
}

void Installs::announce(const QString &id)
{
    Job *job = find(id);
    if (!job || job->announced || job->closed) {
        return;
    }
    job->announced = true;
    // A new install on the card makes earlier Done rows old news.
    for (Job &other : m_jobs) {
        if (&other != job && str(other.props, "state") == QLatin1String("done")) {
            other.closed = true;
        }
    }
    changed();
}

void Installs::onJobChanged(const QString &id, const QVariantMap &raw)
{
    Job *job = find(id);
    if (!job) {
        return;
    }
    const QString before = str(job->props, "state");
    job->props.insert(normalise(raw));
    if (str(job->props, "state") != before) {
        stateChanged(*job, before);
    }
    changed();
}

void Installs::stateChanged(Job &job, const QString &before)
{
    const QString state = str(job.props, "state");
    if (finished(before) && !finished(state)) {
        // Tried again.
        job.closed = false;
        return;
    }
    if (state == QLatin1String("done")) {
        if (!job.announced) {
            // A quick one: only an app worth opening says so.
            if (str(job.props, "desktopId").isEmpty()) {
                job.closed = true;
                return;
            }
            job.announced = true;
        }
        bool othersRunning = false;
        for (const Job &other : std::as_const(m_jobs)) {
            if (&other != &job && other.announced && !other.closed && !finished(str(other.props, "state"))) {
                othersRunning = true;
            }
        }
        if (othersRunning) {
            // Its row simply leaves the shared card; the last to finish
            // brings the card back.
            job.closed = true;
            return;
        }
        for (Job &other : m_jobs) {
            if (&other != &job && str(other.props, "state") == QLatin1String("done")) {
                other.closed = true;
            }
        }
        m_hidden = false;
        m_details = false;
        closeWhenDone(job);
    } else if (state == QLatin1String("failed")) {
        job.announced = true;
        m_hidden = false;
    } else if (state == QLatin1String("waiting-input")) {
        job.announced = true;
        // Hidden, the ring turns sand and waits to be clicked; on screen,
        // the card opens its details with the box to answer in.
        if (!m_hidden) {
            m_details = true;
            Q_EMIT questionAsked(job.id);
        }
    } else if (state == QLatin1String("waiting-password")) {
        job.announced = true;
    }
}

void Installs::closeWhenDone(Job &job)
{
    const QString id = job.id;
    const int ticket = ++job.doneTicket;
    const int after = str(job.props, "desktopId").isEmpty() ? doneMs : doneAppMs;
    QTimer::singleShot(after, this, [this, id, ticket] {
        Job *job = find(id);
        // Tried again since, or already closed.
        if (!job || job->closed || job->doneTicket != ticket || str(job->props, "state") != QLatin1String("done")) {
            return;
        }
        // Someone reading its text keeps it until they are done.
        if (m_details && current() == id && !m_hidden) {
            closeWhenDone(*job);
            return;
        }
        job->closed = true;
        tidy();
        changed();
    });
}

void Installs::onJobRemoved(const QString &id)
{
    Job *job = find(id);
    if (!job) {
        return;
    }
    job->removed = true;
    tidy();
    changed();
}

// Jobs the service no longer has go, unless their Done or Failed card is
// still waiting to be closed.
void Installs::tidy()
{
    for (qsizetype i = m_jobs.size() - 1; i >= 0; --i) {
        const Job &job = m_jobs.at(i);
        const bool keep = !job.closed && job.announced && finished(str(job.props, "state"));
        if ((job.removed && !keep) || (job.closed && (job.removed || finished(str(job.props, "state"))))) {
            m_jobs.removeAt(i);
        }
    }
    if (cardJobs().isEmpty()) {
        m_hidden = false;
        m_details = false;
    }
}

void Installs::onLogLine(const QString &id, const QString &line)
{
    Job *job = find(id);
    if (!job) {
        return;
    }
    job->log += line;
    if (!line.endsWith(QLatin1Char('\n'))) {
        job->log += QLatin1Char('\n');
    }
    if (job->log.size() > logCap) {
        const qsizetype cut = job->log.indexOf(QLatin1Char('\n'), job->log.size() - logCap * 3 / 4);
        job->log.remove(0, cut < 0 ? job->log.size() - logCap * 3 / 4 : cut + 1);
    }
    if (id == current()) {
        Q_EMIT logChanged();
    }
}

void Installs::changed()
{
    // A card that goes away opens again in its short form.
    const bool now = shown();
    if (now != m_wasShown) {
        m_wasShown = now;
        if (!now) {
            m_details = false;
        }
    }
    Q_EMIT jobsChanged();
    Q_EMIT logChanged();
    Q_EMIT shownChanged();
    Q_EMIT detailsChanged();
    if (m_details) {
        fetchLog(current());
    }
    updateTray();
}

void Installs::updateTray()
{
    if (!m_tray) {
        return;
    }
    const bool want = inTray();
    if (want == m_trayHeld) {
        return;
    }
    m_trayHeld = want;
    QDBusConnection session = QDBusConnection::sessionBus();
    if (want) {
        session.registerService(QString::fromLatin1(InstallsTray::serviceName));
    } else {
        session.unregisterService(QString::fromLatin1(InstallsTray::serviceName));
    }
}

void Installs::setDetails(bool on)
{
    if (m_details == on) {
        return;
    }
    m_details = on;
    Q_EMIT detailsChanged();
    if (on) {
        fetchLog(current());
    }
}

void Installs::fetchLog(const QString &id)
{
    Job *job = find(id);
    if (!job || job->logAsked) {
        return;
    }
    job->logAsked = true;
    QDBusMessage message = call(QStringLiteral("Log"));
    message << id;
    message.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, id](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        const QDBusMessage reply = self->reply();
        Job *job = find(id);
        if (!job || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            return;
        }
        // The whole text so far, which holds the lines that came in
        // while it was asked for.
        const QString text = reply.arguments().constFirst().toString();
        if (text.size() >= job->log.size()) {
            job->log = text.right(logCap);
            if (id == current()) {
                Q_EMIT logChanged();
            }
        }
    });
}

void Installs::hide()
{
    if (cardJobs().isEmpty()) {
        return;
    }
    m_hidden = true;
    m_details = false;
    changed();
}

void Installs::show()
{
    if (!m_hidden) {
        return;
    }
    m_hidden = false;
    // Back for a question: straight to the box to answer in.
    if (const Job *job = currentJob(); job && str(job->props, "state") == QLatin1String("waiting-input")) {
        m_details = true;
        changed();
        Q_EMIT questionAsked(job->id);
        return;
    }
    changed();
}

void Installs::close(const QString &id)
{
    Job *job = find(id);
    if (!job) {
        return;
    }
    job->closed = true;
    tidy();
    changed();
}

void Installs::open(const QString &id)
{
    const Job *job = find(id);
    if (!job) {
        return;
    }
    QString app = str(job->props, "desktopId");
    if (app.endsWith(QLatin1String(".desktop"))) {
        app.chop(8);
    }
    if (!app.isEmpty()) {
        // As Start opens apps: launch feedback and the taskbar's starting
        // line come with it.
        QProcess::startDetached(QStringLiteral("kstart"), {QStringLiteral("--application"), app});
    }
    close(id);
}

void Installs::retry(const QString &id)
{
    const Job *job = find(id);
    if (!job || !job->props.value(QStringLiteral("retryable")).toBool()) {
        return;
    }
    QDBusMessage message = call(QStringLiteral("Retry"));
    message << id;
    m_bus.asyncCall(message);
}

void Installs::answer(const QString &id, const QString &text)
{
    QDBusMessage message = call(QStringLiteral("Answer"));
    message << id << text;
    m_bus.asyncCall(message);
}

void Installs::raise(const QString &id)
{
    QDBusMessage message = call(QStringLiteral("Raise"));
    message << id;
    m_bus.asyncCall(message);
}

void Installs::copyLog()
{
    const Job *job = currentJob();
    if (!job) {
        return;
    }
    const QString id = job->id;
    QGuiApplication::clipboard()->setText(job->log);
    // The service keeps all of it; what is here may have lost its start.
    QDBusMessage message = call(QStringLiteral("Log"));
    message << id;
    message.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        const QDBusMessage reply = self->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QString text = reply.arguments().constFirst().toString();
            if (!text.isEmpty()) {
                QGuiApplication::clipboard()->setText(text);
            }
        }
    });
}
