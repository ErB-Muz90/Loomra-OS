// Sees a shutdown or restart through to the end once Plasma has started it.
//
// Plasma signs out before it shuts down: plasma-shutdown asks ksmserver and
// KWin to close every app, stops the session's services and only then asks
// logind to power off. Two things went wrong on the way.
//
// The lid. PowerDevil holds logind's handle-lid-switch lock for the whole
// session and is one of the services stopped while signing out. If the lid
// is closed at that moment (closing it is what started a lid shutdown),
// logind sees a closed lid nobody is handling and suspends, a fraction of a
// second before plasma-shutdown's PowerOff, which logind then refuses
// because a suspend is under way. The PC slept instead of shutting down and
// woke up to a black screen with the session gone. So from the moment a
// shutdown or restart is asked for, this process holds the lid lock itself;
// it is not part of the graphical session, so signing out leaves it running.
//
// Apps with unsaved work. KWin asks each window to close; one that answers
// with "save changes?" stops the sign-out and ksmserver calls the whole
// thing off. That is right when someone is at the screen, but a lid or power
// button shutdown is asked for by someone walking away, so like Windows it
// gives the apps a while and then shuts down anyway. Whatever was still open
// then is written down, and `shutdown-guard --notice` says which apps were
// closed once the desktop is up at the next sign-in.
//
// This was a Python script; it is C++ so a process that sits in every
// session for its whole length costs a few MB rather than about 12. What it
// asks, logs and writes is unchanged, down to the log lines GLib's error
// messages made.

#include "busmonitor.h"
#include "desktopname.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <pwd.h>
#include <unistd.h>

namespace {

// How long a lid or power button shutdown waits for apps before going ahead.
constexpr int Grace = 15;
// After plasma-shutdown goes away, how long to wait for logind's
// PrepareForShutdown before deciding the shutdown was called off.
constexpr int Settle = 3;

const QString Login1 = QStringLiteral("org.freedesktop.login1");
const QString Login1Path = QStringLiteral("/org/freedesktop/login1");
const QString Login1Manager = QStringLiteral("org.freedesktop.login1.Manager");
const QString Properties = QStringLiteral("org.freedesktop.DBus.Properties");
// PowerDevil's name on the session bus: lid, power button and low battery
// actions come from it, other shutdowns from someone at the screen.
const QString PowerDevil = QStringLiteral("org.kde.Solid.PowerManagement");

std::optional<QString> actionFor(const QString &member)
{
    if (member == u"logoutAndShutdown")
        return QStringLiteral("PowerOff");
    if (member == u"logoutAndReboot")
        return QStringLiteral("Reboot");
    return std::nullopt;
}

// os.path.join for one more part, so the paths match the script's exactly.
QString joinPath(const QString &base, const QString &part)
{
    if (base.isEmpty() || base.endsWith(u'/'))
        return base + part;
    return base + u'/' + part;
}

QString expandHome(const QString &rest)
{
    QString home;
    if (qEnvironmentVariableIsSet("HOME")) {
        home = qEnvironmentVariable("HOME");
    } else if (const passwd *pw = ::getpwuid(::getuid())) {
        home = QString::fromLocal8Bit(pw->pw_dir);
    } else {
        return u'~' + rest;
    }
    while (home.endsWith(u'/'))
        home.chop(1);
    const QString out = home + rest;
    return out.isEmpty() ? QStringLiteral("/") : out;
}

const QString &stateDir()
{
    static const QString dir = [] {
        QString base = qEnvironmentVariable("XDG_STATE_HOME");
        if (base.isEmpty())
            base = expandHome(QStringLiteral("/.local/state"));
        return joinPath(base, QStringLiteral("wildos"));
    }();
    return dir;
}

const QString &noticePath()
{
    static const QString path = joinPath(stateDir(), QStringLiteral("closed-at-shutdown.json"));
    return path;
}

void log(const QString &line)
{
    const QByteArray bytes = line.toUtf8() + '\n';
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    std::fflush(stdout);
}

// Where the script would have died with a traceback: the same thing stops
// happening, and the reason goes to stderr.
void failed(const QString &what)
{
    const QByteArray bytes = "shutdown-guard: " + what.toUtf8() + '\n';
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stderr);
    std::fflush(stderr);
}

// GLib's wording for a failed call, which is what the log has always shown.
QString errorText(const QDBusError &error)
{
    if (error.type() == QDBusError::NoReply && error.message().startsWith(u"Did not receive a reply"))
        return QStringLiteral("Timeout was reached");
    if (error.type() == QDBusError::Disconnected)
        return QStringLiteral("The connection is closed");
    return QStringLiteral("GDBus.Error:") + error.name() + QStringLiteral(": ") + error.message();
}

QString wrongType(const QString &method, const QDBusMessage &reply, const QString &expected)
{
    return QStringLiteral("Method “%1” returned type “(%2)”, but expected “%3”")
        .arg(method, reply.signature(), expected);
}

// Python's bool() of whatever came back.
bool truthy(const QVariant &value)
{
    switch (value.metaType().id()) {
    case QMetaType::Bool: return value.toBool();
    case QMetaType::QString: return !value.toString().isEmpty();
    case QMetaType::Double: return value.toDouble() != 0;
    case QMetaType::UChar:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong: return value.toULongLong() != 0;
    default: return value.isValid();
    }
}

bool truthy(const QJsonValue &value)
{
    switch (value.type()) {
    case QJsonValue::Bool: return value.toBool();
    case QJsonValue::Double: return value.toDouble() != 0;
    case QJsonValue::String: return !value.toString().isEmpty();
    case QJsonValue::Array: return !value.toArray().isEmpty();
    case QJsonValue::Object: return !value.toObject().isEmpty();
    default: return false;
    }
}

// Code point order, as Python sorts strings.
bool codePointLess(const QString &a, const QString &b)
{
    const auto ua = a.toUcs4(), ub = b.toUcs4();
    return std::lexicographical_compare(ua.begin(), ua.end(), ub.begin(), ub.end());
}

// json.dumps with its defaults: ASCII only, everything else as \u escapes.
QByteArray jsonString(const QString &s)
{
    QByteArray out = "\"";
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        switch (u) {
        case u'"': out += "\\\""; break;
        case u'\\': out += "\\\\"; break;
        case u'\n': out += "\\n"; break;
        case u'\r': out += "\\r"; break;
        case u'\t': out += "\\t"; break;
        case u'\b': out += "\\b"; break;
        case u'\f': out += "\\f"; break;
        default:
            if (u >= 0x20 && u <= 0x7e)
                out += char(u);
            else
                out += QStringLiteral("\\u%1").arg(uint(u), 4, 16, QLatin1Char('0')).toLatin1();
        }
    }
    return out + '"';
}

// systemd escapes each byte of a unit name as \xNN. The script turned every
// one into a character of its own, so a name with UTF-8 in it comes out as
// Latin-1 mojibake; kept, as nothing reads it back but people.
QString unescape(const QString &s)
{
    const QList<uint> in = s.toUcs4();
    QList<char32_t> out;
    auto hexValue = [](char32_t c) -> int {
        if (c >= '0' && c <= '9')
            return int(c - '0');
        if (c >= 'a' && c <= 'f')
            return int(c - 'a' + 10);
        if (c >= 'A' && c <= 'F')
            return int(c - 'A' + 10);
        return -1;
    };
    // int(text, 16) on the two characters: Python allows a sign or spaces
    // around a single digit too.
    auto parse = [&](char32_t a, char32_t b) -> std::optional<int> {
        const int ha = hexValue(a), hb = hexValue(b);
        if (ha >= 0 && hb >= 0)
            return ha * 16 + hb;
        auto space = [](char32_t c) { return c == ' ' || (c >= '\t' && c <= '\r') || c == 0x1c || c == 0x1d
                                             || c == 0x1e || c == 0x1f || c == 0x85 || c == 0xa0; };
        if (hb >= 0 && (space(a) || a == '+'))
            return hb;
        if (hb >= 0 && a == '-')
            return hb == 0 ? std::optional<int>(0) : std::nullopt;
        if (ha >= 0 && space(b))
            return ha;
        return std::nullopt;
    };
    for (qsizetype i = 0; i < in.size();) {
        if (in[i] == '\\' && i + 1 < in.size() && in[i + 1] == 'x' && i + 4 <= in.size()) {
            if (const auto v = parse(in[i + 2], in[i + 3])) {
                out.append(char32_t(*v));
                i += 4;
                continue;
            }
        }
        out.append(char32_t(in[i]));
        ++i;
    }
    return QString::fromUcs4(out.constData(), out.size());
}

// The app's own name for a systemd unit Plasma started it in:
// app-<id>@<n>.service or app-<id>-<n>.scope, the id its .desktop file.
QString appName(const QString &unit, const QString &description)
{
    QString base = unit.mid(4);
    if (base.endsWith(u".service")) {
        base.chop(8);
        base = base.section(u'@', 0, 0);
    } else if (base.endsWith(u".scope")) {
        base.chop(6);
        const qsizetype dash = base.lastIndexOf(u'-');
        if (dash >= 0)
            base.truncate(dash);
    }
    base = unescape(base);
    QStringList candidates {base};
    const qsizetype dash = base.indexOf(u'-');
    if (dash >= 0) {
        // A launcher's prefix: app-flatpak-<id>-<n>.scope and the like.
        candidates.append(base.mid(dash + 1));
    }
    for (const QString &id : candidates) {
        if (const auto name = desktopAppName(id + QStringLiteral(".desktop")))
            return *name;
    }
    return !description.isEmpty() && !description.startsWith(u"app-") ? description : base;
}

// Apps still running in the session: the ones that didn't close when asked.
// Things started at sign-in (@autostart) are the desktop's own.
QStringList openApps()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("ListUnitsByPatterns"));
    call << QStringList {QStringLiteral("active")}
         << QStringList {QStringLiteral("app-*.service"), QStringLiteral("app-*.scope")};
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        log(QStringLiteral("could not list the open apps: ") + errorText(QDBusError(reply)));
        return {};
    }
    QStringList names;
    if (reply.signature() != u"a(ssssssouso)")
        return names;
    const QDBusArgument units = reply.arguments().at(0).value<QDBusArgument>();
    units.beginArray();
    while (!units.atEnd()) {
        QString name, description, load, active, sub, following, jobType;
        QDBusObjectPath path, jobPath;
        uint job = 0;
        units.beginStructure();
        units >> name >> description >> load >> active >> sub >> following >> path >> job >> jobType >> jobPath;
        units.endStructure();
        // What Plasma opens gets a unit of its own, named with a random
        // instance (app-<id>@<n>.service). Packaged background services
        // such as the remote desktop server have no instance, and those
        // started at sign-in have "autostart" as theirs.
        if (name.endsWith(u".service") && (!name.contains(u'@') || name.contains(u"@autostart.")))
            continue;
        const QString label = appName(name, description);
        if (!label.isEmpty() && !names.contains(label))
            names.append(label);
    }
    units.endArray();
    std::sort(names.begin(), names.end(), codePointLess);
    return names;
}

bool makeDirs(const QString &path)
{
    return QDir().mkpath(path) && QFileInfo(path).isDir();
}

class Guard : public QObject
{
    Q_OBJECT

public:
    bool start();

public Q_SLOTS:
    void prepareForShutdown(const QDBusMessage &message);
    void busGone();

private:
    struct Pending {
        QString action;
        bool lid;
        double at;
    };

    void asked(const QString &member, const QString &sender);
    bool holdLid();
    void releaseLid();
    bool logindFlag(const QString &property);
    void shutdownGone();
    void settle();
    void deadline();

    QDBusConnection m_session = QDBusConnection::sessionBus();
    QDBusConnection m_system = QDBusConnection::systemBus();
    QString m_powerdevil;
    int m_lock = -1;
    std::optional<Pending> m_pending;
    QTimer m_timer;
    BusMonitor m_monitor;
};

bool Guard::start()
{
    if (!m_session.isConnected()) {
        failed(QStringLiteral("no session bus: ") + m_session.lastError().message());
        return false;
    }
    if (!m_system.isConnected()) {
        failed(QStringLiteral("no system bus: ") + m_system.lastError().message());
        return false;
    }
    m_timer.setSingleShot(true);
    // Never early: GLib's whole-second timeouts fired at the second or
    // within the one after, and a coarse Qt timer may go off before it.
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Guard::deadline);

    auto *powerdevil = new QDBusServiceWatcher(PowerDevil, m_session, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(powerdevil, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                // A name gone is kept: PowerDevil stops during the sign-out
                // its own call started, and the call is matched to it after.
                if (!owner.isEmpty())
                    m_powerdevil = owner;
            });
    const QDBusReply<QString> owner = m_session.interface()->serviceOwner(PowerDevil);
    if (owner.isValid() && m_powerdevil.isEmpty())
        m_powerdevil = owner.value();

    auto *shutdown = new QDBusServiceWatcher(QStringLiteral("org.kde.Shutdown"), m_session,
                                             QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(shutdown, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &old, const QString &) {
                if (!old.isEmpty())
                    shutdownGone();
            });

    m_system.connect(Login1, Login1Path, Login1Manager, QStringLiteral("PrepareForShutdown"), this,
                     SLOT(prepareForShutdown(QDBusMessage)));

    // GLib's shared bus connections end the process when the bus goes.
    for (QDBusConnection *bus : {&m_session, &m_system})
        bus->connect(QString(), QStringLiteral("/org/freedesktop/DBus/Local"),
                     QStringLiteral("org.freedesktop.DBus.Local"), QStringLiteral("Disconnected"), this,
                     SLOT(busGone()));

    // org.kde.Shutdown's calls, seen as a monitor on a connection of their
    // own: every way of shutting down in Plasma goes through them.
    m_monitor.onMessage = [this](const BusMonitor::Message &m) {
        // The lid lock has to be taken within the fraction of a second
        // before PowerDevil stops, so this is the first thing that happens.
        if (m.type == 1 && m.interface == u"org.kde.Shutdown" && actionFor(m.member))
            asked(m.member, m.sender);
    };
    QString error;
    const QStringList rules {
        QStringLiteral("type='method_call',interface='org.kde.Shutdown',member='logoutAndShutdown'"),
        QStringLiteral("type='method_call',interface='org.kde.Shutdown',member='logoutAndReboot'"),
    };
    if (!m_monitor.start(rules, &error)) {
        failed(QStringLiteral("could not watch the session bus: ") + error);
        return false;
    }
    return true;
}

void Guard::busGone()
{
    std::raise(SIGTERM);
}

void Guard::asked(const QString &member, const QString &sender)
{
    const QString action = *actionFor(member);
    if (!holdLid())
        return;
    const bool unattended = !sender.isEmpty() && sender == m_powerdevil;
    const bool lid = logindFlag(QStringLiteral("LidClosed"));
    log(QStringLiteral("%1 asked for by %2%3")
            .arg(action, unattended ? QStringLiteral("PowerDevil") : sender.isEmpty() ? QStringLiteral("someone") : sender,
                 lid ? QStringLiteral(", lid closed") : QString()));
    if (unattended) {
        timespec now;
        ::clock_gettime(CLOCK_REALTIME, &now);
        m_pending = Pending {action, lid, double(now.tv_sec) + double(now.tv_nsec) / 1e9};
        m_timer.start(Grace * 1000);
    }
}

bool Guard::holdLid()
{
    if (m_lock >= 0)
        return true;
    QDBusMessage call = QDBusMessage::createMethodCall(Login1, Login1Path, Login1Manager, QStringLiteral("Inhibit"));
    call << QStringLiteral("handle-lid-switch") << QStringLiteral("Loomra OS") << QStringLiteral("Shutting down")
         << QStringLiteral("block");
    const QDBusMessage reply = m_system.call(call, QDBus::Block, 3000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        log(QStringLiteral("could not hold the lid: ") + errorText(QDBusError(reply)));
        return true;
    }
    if (reply.signature() != u"h") {
        log(QStringLiteral("could not hold the lid: ") + wrongType(QStringLiteral("Inhibit"), reply, QStringLiteral("(h)")));
        return true;
    }
    const auto fd = qdbus_cast<QDBusUnixFileDescriptor>(reply.arguments().at(0));
    if (!fd.isValid()) {
        failed(QStringLiteral("logind's Inhibit reply carried no file descriptor"));
        return false;
    }
    // Ours alone: Qt closes its copy with the reply.
    m_lock = ::fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 0);
    return true;
}

void Guard::releaseLid()
{
    if (m_lock >= 0) {
        ::close(m_lock);
        m_lock = -1;
    }
}

bool Guard::logindFlag(const QString &property)
{
    QDBusMessage call = QDBusMessage::createMethodCall(Login1, Login1Path, Properties, QStringLiteral("Get"));
    call << Login1Manager << property;
    const QDBusMessage reply = m_system.call(call, QDBus::Block, 3000);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.signature() != u"v")
        return false;
    return truthy(qdbus_cast<QDBusVariant>(reply.arguments().at(0)).variant());
}

void Guard::prepareForShutdown(const QDBusMessage &message)
{
    if (message.arguments().isEmpty() || !truthy(message.arguments().at(0)))
        return;
    // Under way: logind ignores the lid from here on, and this process
    // ends with the session.
    m_timer.stop();
    m_pending.reset();
}

void Guard::shutdownGone()
{
    // plasma-shutdown quits once it has asked logind, or when the sign-out
    // was called off. Someone at the screen who called it off gets the lid
    // back; an unattended shutdown waits for its deadline.
    if (m_lock >= 0 && !m_pending)
        QTimer::singleShot(Settle * 1000, Qt::PreciseTimer, this, &Guard::settle);
}

void Guard::settle()
{
    if (!m_pending && !logindFlag(QStringLiteral("PreparingForShutdown"))) {
        log(QStringLiteral("the shutdown was called off"));
        releaseLid();
    }
}

void Guard::deadline()
{
    const std::optional<Pending> pending = std::exchange(m_pending, std::nullopt);
    if (!pending || logindFlag(QStringLiteral("PreparingForShutdown")))
        return;
    const QStringList apps = openApps();
    log(QStringLiteral("apps still open after %1 s: %2; going ahead without them")
            .arg(Grace)
            .arg(apps.isEmpty() ? QStringLiteral("none") : apps.join(QStringLiteral(", "))));
    if (!apps.isEmpty()) {
        QByteArray list;
        for (const QString &app : apps)
            list += (list.isEmpty() ? "" : ", ") + jsonString(app);
        // round() in Python rounds halves to even, as nearbyint does.
        const QByteArray json = "{\"t\": " + QByteArray::number(qint64(std::nearbyint(pending->at)))
            + ", \"lid\": " + (pending->lid ? "true" : "false") + ", \"apps\": [" + list
            + "], \"action\": " + jsonString(pending->action) + "}";
        const QByteArray target = QFile::encodeName(noticePath());
        const QByteArray temporary = target + ".new";
        if (!makeDirs(stateDir())) {
            failed(QStringLiteral("could not make ") + stateDir());
            return;
        }
        const int fd = ::open(temporary.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
        bool written = fd >= 0 && ::write(fd, json.constData(), size_t(json.size())) == json.size();
        if (fd >= 0)
            written = ::close(fd) == 0 && written;
        if (!written || ::rename(temporary.constData(), target.constData()) != 0) {
            failed(QStringLiteral("could not write %1: %2").arg(noticePath(), QString::fromLocal8Bit(std::strerror(errno))));
            return;
        }
    }
    QDBusMessage call = QDBusMessage::createMethodCall(Login1, Login1Path, Login1Manager, pending->action);
    call << false;
    const QDBusMessage reply = m_system.call(call, QDBus::Block, 10000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        // Better asleep with the lid shut than on all night.
        log(QStringLiteral("logind refused %1: %2").arg(pending->action, errorText(QDBusError(reply))));
        ::unlink(QFile::encodeName(noticePath()).constData());
        releaseLid();
    }
}

QString joinNames(const QStringList &apps)
{
    if (apps.size() == 1)
        return apps.first();
    return apps.mid(0, apps.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + apps.last();
}

// Says which apps the last unattended shutdown closed. Run once the desktop
// is up (wildos-shutdown-notice.service): a notification sent while Plasma
// is still starting goes straight to its history unseen.
int notice()
{
    const QByteArray path = QFile::encodeName(noticePath());
    QJsonObject data;
    {
        const int fd = ::open(path.constData(), O_RDONLY | O_CLOEXEC);
        if (fd < 0 && errno == ENOENT)
            return 0;
        if (fd >= 0) {
            QFile file;
            if (file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
                const QByteArray text = file.readAll();
                QJsonParseError error;
                const QJsonDocument doc = QJsonDocument::fromJson(text, &error);
                // Qt takes only an object or an array at the top; Python
                // also reads a lone number or string, then fails on it.
                QJsonParseError wrappedError;
                const QJsonDocument wrapped = QJsonDocument::fromJson('[' + text + ']', &wrappedError);
                if (error.error != QJsonParseError::NoError && wrappedError.error == QJsonParseError::NoError
                    && wrapped.array().size() == 1) {
                    failed(QStringLiteral("%1 holds no JSON object").arg(noticePath()));
                    return 1;
                }
                if (error.error == QJsonParseError::NoError) {
                    if (!doc.isObject()) {
                        failed(QStringLiteral("%1 holds no JSON object").arg(noticePath()));
                        return 1;
                    }
                    data = doc.object();
                }
            } else {
                ::close(fd);
            }
        }
    }
    QStringList apps;
    const QJsonValue listed = data.value(QStringLiteral("apps"));
    if (listed.isArray()) {
        for (const QJsonValue &app : listed.toArray()) {
            if (app.isString())
                apps.append(app.toString());
        }
    } else if (listed.isString()) {
        // Python goes through a string a character at a time.
        for (const uint u : listed.toString().toUcs4())
            apps.append(QString::fromUcs4(std::array {char32_t(u)}.data(), 1));
    } else if (listed.isObject()) {
        apps = listed.toObject().keys();
    } else if (!listed.isUndefined()) {
        failed(QStringLiteral("apps in %1 is not a list").arg(noticePath()));
        return 1;
    }
    if (apps.isEmpty()) {
        if (::unlink(path.constData()) != 0) {
            failed(QStringLiteral("could not remove %1: %2").arg(noticePath(), QString::fromLocal8Bit(std::strerror(errno))));
            return 1;
        }
        return 0;
    }
    const QString names = joinNames(apps);
    const bool one = apps.size() == 1;
    const QString did = data.value(QStringLiteral("action")) == QJsonValue(QStringLiteral("Reboot"))
        ? QStringLiteral("restarted")
        : QStringLiteral("shut down");
    const QString start = truthy(data.value(QStringLiteral("lid")))
        ? QStringLiteral("You closed the lid while %1 %2 still open").arg(names, one ? u"was" : u"were")
        : QStringLiteral("The PC %1 while %2 %3 still open").arg(did, names, one ? u"was" : u"were");
    const QString body = QStringLiteral("%1. %2 didn't close within %3 seconds, so Loomra OS %4 anyway. "
                                        "Anything you hadn't saved in %5 may be lost.")
                             .arg(start, one ? u"It" : u"They", QString::number(Grace), did, one ? u"it" : u"them");
    const QString title = one ? QStringLiteral("%1 was closed without saving").arg(apps.first())
                              : QStringLiteral("Apps were closed without saving");

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    // Stays until read (expiry 0): it is about lost work.
    call << QStringLiteral("Loomra OS") << uint(0) << QStringLiteral("dialog-warning") << title << body << QStringList()
         << QVariantMap {{QStringLiteral("urgency"), QVariant::fromValue(uchar(1))}} << int(0);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 10000);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        // Kept for the next sign-in.
        log(QStringLiteral("could not show the notice: ") + errorText(QDBusError(reply)));
        return 1;
    }
    if (::unlink(path.constData()) != 0) {
        failed(QStringLiteral("could not remove %1: %2").arg(noticePath(), QString::fromLocal8Bit(std::strerror(errno))));
        return 1;
    }
    log(QStringLiteral("told the person: ") + body);
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    const bool showNotice = argc == 2 && std::strcmp(argv[1], "--notice") == 0;
    if (argc > 1 && !showNotice) {
        std::fputs("usage: shutdown-guard [--notice]\n", stderr);
        return 2;
    }
    QCoreApplication app(argc, argv);
    if (showNotice)
        return notice();
    Guard guard;
    if (!guard.start())
        return 1;
    return app.exec();
}

#include "main.moc"
