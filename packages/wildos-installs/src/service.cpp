#include "service.h"
#include "appinfo.h"
#include "procinfo.h"
#include "text.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QProcess>

namespace
{
const QString objectPath = QStringLiteral("/org/wildos/Installs");
const QString interfaceName = QStringLiteral("org.wildos.Installs1");
// The whole log the card's Copy gives; older text is let go past this.
constexpr int logLimit = 1 << 20;
// Long enough for a desktop that missed the signal to read the outcome
// with Jobs(); the card keeps its own Done or Failed after that.
constexpr int keepFinishedMs = 30 * 1000;
constexpr int idleMs = 60 * 1000;

const QStringList privateKeys = {QStringLiteral("pid"), QStringLiteral("retryCommand"), QStringLiteral("command")};
}

Service::Service(QObject *parent)
    : QObject(parent)
{
    m_names = new QDBusServiceWatcher(this);
    m_names->setConnection(QDBusConnection::systemBus());
    m_names->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_names, &QDBusServiceWatcher::serviceUnregistered, this, &Service::nameGone);

    // LogLine at most about ten times a second, lines batched.
    m_flush.setInterval(100);
    connect(&m_flush, &QTimer::timeout, this, &Service::flushLogs);
    m_flush.start();

    m_helpers.setInterval(3000);
    connect(&m_helpers, &QTimer::timeout, this, &Service::checkHelpers);
    m_helpers.start();

    m_idle.setSingleShot(true);
    m_idle.setInterval(idleMs);
    connect(&m_idle, &QTimer::timeout, this, &Service::idleCheck);
    m_idle.start();
}

Service::~Service()
{
    qDeleteAll(m_jobs);
}

bool Service::start()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(objectPath, this, QDBusConnection::ExportScriptableContents)) {
        return false;
    }
    return true;
}

void Service::poke()
{
    m_idle.start();
}

void Service::idleCheck()
{
    bool busy = m_busyCheck && m_busyCheck();
    for (const Job *job : std::as_const(m_jobs)) {
        if (!job->finished) {
            busy = true;
        }
    }
    if (busy) {
        m_idle.start();
        return;
    }
    QCoreApplication::quit();
}

uint Service::callerUid() const
{
    if (!calledFromDBus()) {
        return 0;
    }
    return connection().interface()->serviceUid(message().service()).value();
}

uint Service::callerPid() const
{
    if (!calledFromDBus()) {
        return 0;
    }
    return connection().interface()->servicePid(message().service()).value();
}

bool Service::denyUnlessRoot()
{
    if (callerUid() == 0) {
        return false;
    }
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Loomra OS's own helpers report installs"));
    return true;
}

bool Service::maySee(const Job *job, uint uid) const
{
    return uid == 0 || job->owner == 0 || job->owner == uid;
}

bool Service::mayTouch(const Job *job, uint uid) const
{
    return uid == 0 || job->owner == uid;
}

void Service::watchName(const QString &name)
{
    if (!name.isEmpty() && !m_names->watchedServices().contains(name)) {
        m_names->addWatchedService(name);
    }
}

void Service::subscribe()
{
    if (!calledFromDBus()) {
        return;
    }
    const QString name = message().service();
    if (!m_subscribers.contains(name)) {
        m_subscribers.insert(name, callerUid());
        watchName(name);
    }
}

void Service::nameGone(const QString &name)
{
    m_subscribers.remove(name);
    m_names->removeWatchedService(name);
    for (Job *job : m_jobs.values()) {
        if (job->relay == name && !job->finished) {
            // The terminal closed while the installer was still running in it.
            finish(job, false, Text::tr("The window the install was running in was closed."));
        }
    }
}

QVariantMap Service::published(const Job *job) const
{
    QVariantMap out = job->props;
    for (const QString &key : privateKeys) {
        out.remove(key);
    }
    return out;
}

Job *Service::create(QVariantMap props, uint owner)
{
    props = normaliseProps(props);
    const QVariantMap defaults = {
        {QStringLiteral("app"), QString()},
        {QStringLiteral("icon"), QString()},
        {QStringLiteral("desktopId"), QString()},
        {QStringLiteral("state"), QStringLiteral("queued")},
        {QStringLiteral("progress"), -1.0},
        {QStringLiteral("left"), QString()},
        {QStringLiteral("right"), QString()},
        {QStringLiteral("note"), QString()},
        {QStringLiteral("stages"), QVariant::fromValue(Stages())},
        {QStringLiteral("stageHint"), QString()},
        {QStringLiteral("retryable"), false},
        {QStringLiteral("source"), QStringLiteral("helper")},
        {QStringLiteral("queuedBehind"), QString()},
    };
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
        if (!props.contains(it.key())) {
            props.insert(it.key(), it.value());
        }
    }
    auto *job = new Job;
    // Unique across restarts of the service, so a card left from an
    // earlier run is never mistaken for a new job.
    job->serial = m_next++;
    job->id = QStringLiteral("%1-%2").arg(QString::number(QDateTime::currentSecsSinceEpoch(), 36)).arg(job->serial);
    job->owner = owner;
    props.insert(QStringLiteral("owner"), owner);
    job->retryCommand = props.value(QStringLiteral("retryCommand")).toStringList();
    if (props.contains(QStringLiteral("pid"))) {
        job->pids.append(props.value(QStringLiteral("pid")).toUInt());
    }
    job->props = props;
    m_jobs.insert(job->id, job);
    poke();
    Q_EMIT JobAdded(job->id, published(job));
    return job;
}

void Service::change(Job *job, const QVariantMap &incoming)
{
    if (!job || job->finished) {
        return;
    }
    const QVariantMap changes = normaliseProps(incoming);
    QVariantMap changed;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        if (it.key() == QLatin1String("owner")) {
            continue;
        }
        if (it.key() == QLatin1String("retryCommand")) {
            job->retryCommand = it.value().toStringList();
            continue;
        }
        if (it.key() == QLatin1String("pid")) {
            const uint pid = it.value().toUInt();
            if (!job->pids.contains(pid)) {
                job->pids.append(pid);
            }
            continue;
        }
        if (job->props.value(it.key()) != it.value()) {
            job->props.insert(it.key(), it.value());
            if (!privateKeys.contains(it.key())) {
                changed.insert(it.key(), it.value());
            }
        }
    }
    poke();
    if (!changed.isEmpty()) {
        Q_EMIT JobChanged(job->id, changed);
    }
}

void Service::takeLines(Job *job, const QString &text)
{
    // A carriage return without a newline redraws the line in a terminal
    // ("Reading database ... 45%"): only what it ends up showing is kept.
    auto settle = [](const QString &line) {
        QString l = line;
        while (l.endsWith(QLatin1Char('\r'))) {
            l.chop(1);
        }
        const int cr = l.lastIndexOf(QLatin1Char('\r'));
        return cr >= 0 ? l.mid(cr + 1) : l;
    };
    for (const QChar c : text) {
        if (c == QLatin1Char('\n')) {
            const QString line = settle(job->partial);
            job->partial.clear();
            job->log.append(line + QLatin1Char('\n'));
            job->pendingLines.append(line);
        } else {
            if (job->partial.isEmpty()) {
                job->partialAge.start();
            }
            job->partial.append(c);
        }
    }
    if (job->log.size() > logLimit) {
        const int cut = job->log.indexOf(QLatin1Char('\n'), job->log.size() - logLimit);
        job->log.remove(0, cut < 0 ? job->log.size() - logLimit : cut + 1);
    }
}

void Service::appendLog(Job *job, const QString &text)
{
    if (!job || text.isEmpty()) {
        return;
    }
    takeLines(job, Text::plain(text));
    poke();
}

void Service::flushLogs()
{
    for (Job *job : std::as_const(m_jobs)) {
        // A prompt that waits on the same line ("Continue? [Y/n] ") is sent
        // once it has stood still for a moment.
        if (!job->partial.isEmpty() && job->partialAge.isValid() && job->partialAge.elapsed() > 400) {
            takeLines(job, QStringLiteral("\n"));
        }
        if (job->pendingLines.isEmpty()) {
            continue;
        }
        const QString lines = job->pendingLines.join(QLatin1Char('\n'));
        job->pendingLines.clear();
        for (auto it = m_subscribers.cbegin(); it != m_subscribers.cend(); ++it) {
            if (!maySee(job, it.value())) {
                continue;
            }
            QDBusMessage signal = QDBusMessage::createTargetedSignal(it.key(), objectPath, interfaceName, QStringLiteral("LogLine"));
            signal << job->id << lines;
            QDBusConnection::systemBus().send(signal);
        }
    }
}

void Service::finish(Job *job, bool ok, const QString &message)
{
    if (!job || job->finished) {
        return;
    }
    if (job->asking) {
        QDBusConnection::systemBus().send(job->ask.createErrorReply(QDBusError::Failed, QStringLiteral("The install ended before it was answered")));
        job->asking = false;
    }
    if (!job->partial.isEmpty()) {
        takeLines(job, QStringLiteral("\n"));
    }
    flushLogs();
    QVariantMap changes = {
        {QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("failed")},
        {QStringLiteral("queuedBehind"), QString()},
    };
    if (ok) {
        changes.insert(QStringLiteral("progress"), 1.0);
        changes.insert(QStringLiteral("left"), QString());
        changes.insert(QStringLiteral("right"), QString());
    }
    if (!message.isEmpty() || !ok) {
        changes.insert(QStringLiteral("note"), message);
    }
    change(job, changes);
    job->finished = true;
    const QString id = job->id;
    QTimer::singleShot(keepFinishedMs, this, [this, id] {
        if (Job *j = m_jobs.value(id)) {
            drop(j);
        }
    });
    // Anything queued behind it moves up.
    for (Job *other : std::as_const(m_jobs)) {
        if (!other->finished && other->props.value(QStringLiteral("queuedBehind")).toString() == id) {
            Job *next = firstActive(other);
            change(other, {{QStringLiteral("queuedBehind"), next ? next->id : QString()}});
        }
    }
    bool anyOpen = false;
    for (const Job *other : std::as_const(m_jobs)) {
        anyOpen = anyOpen || !other->finished;
    }
    if (!anyOpen) {
        AppInfoLookup::instance()->release();
    }
}

void Service::drop(Job *job)
{
    if (!job || !m_jobs.contains(job->id)) {
        return;
    }
    if (job->asking) {
        QDBusConnection::systemBus().send(job->ask.createErrorReply(QDBusError::Failed, QStringLiteral("The install ended before it was answered")));
    }
    m_jobs.remove(job->id);
    Q_EMIT JobRemoved(job->id);
    delete job;
    poke();
}

Job *Service::jobForProcess(uint pid) const
{
    const QList<Proc::Entry> chain = Proc::ancestry(pid);
    for (const Proc::Entry &e : chain) {
        for (Job *job : m_jobs) {
            if (!job->finished && job->pids.contains(e.pid)) {
                return job;
            }
        }
    }
    return nullptr;
}

Job *Service::firstActive(const Job *except) const
{
    Job *first = nullptr;
    for (Job *job : m_jobs) {
        if (job == except || job->finished || job->state() == QLatin1String("queued")) {
            continue;
        }
        if (!first || job->serial < first->serial) {
            first = job;
        }
    }
    return first;
}

void Service::sendToRelay(Job *job, const QString &member, const QVariantList &args)
{
    if (!job || job->relay.isEmpty()) {
        return;
    }
    QDBusMessage signal = QDBusMessage::createTargetedSignal(job->relay, QStringLiteral("/org/wildos/Installs/Relay"),
                                                             QStringLiteral("org.wildos.Installs1.Relay"), member);
    signal.setArguments(args);
    QDBusConnection::systemBus().send(signal);
}

void Service::checkHelpers()
{
    for (Job *job : m_jobs.values()) {
        if (job->finished || !job->relay.isEmpty() || job->pids.isEmpty() || job->source() != QLatin1String("helper")) {
            continue;
        }
        bool alive = false;
        for (uint pid : std::as_const(job->pids)) {
            alive = alive || Proc::alive(pid);
        }
        if (!alive) {
            finish(job, false, Text::tr("The install stopped before it finished."));
        }
    }
}

JobMap Service::Jobs()
{
    subscribe();
    const uint uid = callerUid();
    JobMap out;
    for (const Job *job : std::as_const(m_jobs)) {
        if (maySee(job, uid)) {
            out.insert(job->id, published(job));
        }
    }
    poke();
    return out;
}

QString Service::Log(const QString &id)
{
    subscribe();
    const Job *job = m_jobs.value(id);
    if (!job || !maySee(job, callerUid())) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such install"));
        return {};
    }
    return job->log + job->partial;
}

void Service::Answer(const QString &id, const QString &text)
{
    Job *job = m_jobs.value(id);
    if (!job || !mayTouch(job, callerUid())) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Not your install"));
        return;
    }
    if (job->state() != QLatin1String("waiting-input")) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("This install is not waiting for an answer"));
        return;
    }
    if (job->asking) {
        job->asking = false;
        QDBusConnection::systemBus().send(job->ask.createReply(text));
    } else if (!job->relay.isEmpty()) {
        sendToRelay(job, QStringLiteral("Input"), {id, text});
    } else {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Nothing is listening for an answer"));
        return;
    }
    job->relayWaiting = false;
    // A terminal echoes the answer itself.
    if (job->relay.isEmpty()) {
        appendLog(job, text + QLatin1Char('\n'));
    }
    change(job, {{QStringLiteral("state"), QStringLiteral("installing")}, {QStringLiteral("note"), QString()}});
}

void Service::Retry(const QString &id)
{
    Job *job = m_jobs.value(id);
    if (!job || !mayTouch(job, callerUid()) && job->owner != 0) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Not your install"));
        return;
    }
    if (!job->props.value(QStringLiteral("retryable")).toBool()) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("This install cannot be tried again from here"));
        return;
    }
    Q_EMIT RetryRequested(id);
    if (!job->retryCommand.isEmpty()) {
        // The command came from root (Begin or Update), never from the caller.
        QProcess::startDetached(job->retryCommand.first(), job->retryCommand.mid(1), QStringLiteral("/"));
    }
    drop(job);
}

void Service::Raise(const QString &id)
{
    RaiseWithToken(id, QString());
}

void Service::RaiseWithToken(const QString &id, const QString &token)
{
    Job *job = m_jobs.value(id);
    if (!job || !maySee(job, callerUid())) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Not your install"));
        return;
    }
    sendToRelay(job, QStringLiteral("Raise"), {id, token});
    Q_EMIT RaiseRequested(id);
}

QString Service::Begin(const QVariantMap &props)
{
    if (denyUnlessRoot()) {
        return {};
    }
    QVariantMap p = normaliseProps(props);
    const uint owner = p.value(QStringLiteral("owner")).toUInt();
    QList<uint> extraPids;
    if (!p.contains(QStringLiteral("pid"))) {
        // "$(timeout busctl ... | sed ...)" puts a subshell and timeout in
        // between, so the script's own process and its subshells (which
        // keep its name) all count, up to whatever started the script.
        static const QStringList tools = {QStringLiteral("busctl"), QStringLiteral("gdbus"), QStringLiteral("dbus-send"),
                                          QStringLiteral("qdbus"), QStringLiteral("qdbus6"), QStringLiteral("timeout")};
        const QList<Proc::Entry> chain = Proc::ancestry(callerPid());
        QList<uint> pids;
        QString script;
        for (const Proc::Entry &e : chain) {
            if (script.isEmpty() && tools.contains(e.comm)) {
                continue;
            }
            if (script.isEmpty()) {
                script = e.comm;
            } else if (e.comm != script) {
                break;
            }
            pids.append(e.pid);
        }
        if (pids.isEmpty()) {
            pids.append(callerPid());
        }
        p.insert(QStringLiteral("pid"), pids.takeFirst());
        extraPids = pids;
    }
    if (!p.contains(QStringLiteral("source"))) {
        p.insert(QStringLiteral("source"), QStringLiteral("helper"));
    }
    if (!p.contains(QStringLiteral("state"))) {
        p.insert(QStringLiteral("state"), QStringLiteral("installing"));
    }
    if (!p.contains(QStringLiteral("retryable")) && !p.value(QStringLiteral("retryCommand")).toStringList().isEmpty()) {
        p.insert(QStringLiteral("retryable"), true);
    }
    // A helper that names a package but not the app gets the app's own
    // name and icon, as the Store shows them.
    if (p.value(QStringLiteral("app")).toString().isEmpty() && props.contains(QStringLiteral("package"))) {
        const AppInfo info = AppInfoLookup::instance()->forPackage(props.value(QStringLiteral("package")).toString());
        p.insert(QStringLiteral("app"), info.name);
        if (!p.contains(QStringLiteral("icon"))) {
            p.insert(QStringLiteral("icon"), info.icon);
        }
        if (!p.contains(QStringLiteral("desktopId"))) {
            p.insert(QStringLiteral("desktopId"), info.desktopId);
        }
    }
    Job *job = create(p, owner);
    job->pids += extraPids;
    return job->id;
}

void Service::Update(const QString &id, const QVariantMap &props)
{
    if (denyUnlessRoot()) {
        return;
    }
    Job *job = m_jobs.value(id);
    if (!job) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("No such install"));
        return;
    }
    change(job, props);
}

void Service::AppendLog(const QString &id, const QString &text)
{
    if (denyUnlessRoot()) {
        return;
    }
    appendLog(m_jobs.value(id), text);
}

void Service::Finish(const QString &id, bool ok, const QString &message)
{
    if (denyUnlessRoot()) {
        return;
    }
    finish(m_jobs.value(id), ok, message);
}

QString Service::Ask(const QString &id, const QString &question)
{
    if (denyUnlessRoot()) {
        return {};
    }
    Job *job = m_jobs.value(id);
    if (!job || job->finished || job->asking) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("This install cannot ask now"));
        return {};
    }
    setDelayedReply(true);
    job->asking = true;
    job->ask = message();
    change(job, {{QStringLiteral("state"), QStringLiteral("waiting-input")}, {QStringLiteral("note"), question}, {QStringLiteral("left"), Text::tr("Waiting for you")}});
    return {};
}
