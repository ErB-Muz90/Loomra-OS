// Advanced protection's "Ignore new USB devices while locked".
//
// With USB protection on (USBGuard), memory sticks, keyboards, mice, webcams
// and audio devices normally work as soon as they are plugged in, and
// anything else waits to be allowed from the shield on the taskbar. While the
// screen of the signed-in person is locked, this holds back every device
// plugged in, of any kind: USBGuard's InsertedDevicePolicy goes to block for
// as long as the lock lasts.
//
// Devices already connected keep working throughout. One that drops off and
// comes back by itself while the PC is locked (a keyboard's receiver waking
// up with the PC, a hub resetting) is let back in when it matches a device
// that was there when the screen locked: same id, serial number, name and
// port. Devices on the PC's internal ports (a laptop's touchscreen) are
// always let back in.
//
// At sign-in the policy goes back to what it was, and each device that
// arrived during the lock is reconnected on its port, so USBGuard decides on
// it as if it had just been plugged in: a memory stick then works, and
// anything else waits to be allowed, with the taskbar asking about it now
// that someone is there (security-notify waits for the unlock).
//
// Does nothing while usb_locked is off in /etc/wildos/advanced-protection
// or USBGuard is not running.
//
// This was a Python script; it keeps that script's behaviour exactly,
// including its log lines and the way it reads text, so the parsing helpers
// below follow Python's rules for lines, whitespace and paths.

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <cerrno>
#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace {

// Only the tests set this, to point the files and sysfs at a scratch tree.
const QString root = qEnvironmentVariable("WILDOS_USB_LOCK_TEST_ROOT");
const QString STORE = root + u"/etc/wildos/advanced-protection"_s;
const QString USBGUARD_CONF = root + u"/etc/usbguard/usbguard-daemon.conf"_s;
const QString USB_DEVICES = root + u"/sys/bus/usb/devices"_s;
const QString LOGIN1 = u"org.freedesktop.login1"_s;
const QString PROPERTIES = u"org.freedesktop.DBus.Properties"_s;
constexpr int POLL = 2;

constexpr auto RE = QRegularExpression::UseUnicodePropertiesOption;

// "12: block id 046d:c52b serial "..." name "..." hash ... via-port "1-2" ..."
const QRegularExpression DEVICE(u"^(\\d+): (allow|block|reject) (.*)$"_s, RE);
const QRegularExpression PORT(QRegularExpression::anchoredPattern(u"\\d+-\\d+(\\.\\d+)*"_s), RE);

void log(const QStringList &parts)
{
    const QByteArray line = parts.join(u' ').toUtf8() + '\n';
    fwrite(line.constData(), 1, line.size(), stdout);
    fflush(stdout);
}

bool pySpace(QChar c)
{
    switch (c.unicode()) {
    case '\t': case '\n': case 0x0b: case 0x0c: case '\r':
    case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x85:
        return true;
    }
    const auto cat = c.category();
    return cat == QChar::Separator_Space || cat == QChar::Separator_Line || cat == QChar::Separator_Paragraph;
}

QString pyStrip(const QString &s)
{
    qsizetype start = 0, end = s.size();
    while (start < end && pySpace(s.at(start)))
        ++start;
    while (end > start && pySpace(s.at(end - 1)))
        --end;
    return s.mid(start, end - start);
}

// Python's repr() of a plain string, as it appears in OSError messages.
QString pyRepr(const QString &s)
{
    const QChar quote = s.contains(u'\'') && !s.contains(u'"') ? u'"' : u'\'';
    QString out = quote;
    for (QChar c : s) {
        if (c == u'\\' || c == quote)
            out += u'\\';
        out += c;
    }
    return out + quote;
}

QString osError(int err, const QString &filename = {})
{
    QString text = u"[Errno %1] %2"_s.arg(err).arg(QString::fromLocal8Bit(strerror(err)));
    if (!filename.isNull())
        text += u": "_s + pyRepr(filename);
    return text;
}

// Lines as iterating over a text file gives them: \r and \r\n count as \n.
std::optional<QStringList> fileLines(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    QString text = QString::fromUtf8(f.readAll());
    text.replace(u"\r\n"_s, u"\n"_s);
    text.replace(u'\r', u'\n');
    return text.split(u'\n');
}

// str.splitlines(), which also breaks at form feeds and the Unicode separators.
QStringList splitLines(const QString &text)
{
    static const QRegularExpression breaks(u"\r\n|[\n\r\x0b\x0c\x1c\x1d\x1e\u0085  ]"_s);
    QStringList lines = text.split(breaks);
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}

bool storeOn()
{
    QString value = u"on"_s;
    const QString key = u"usb_locked="_s;
    for (const QString &line : fileLines(STORE).value_or(QStringList()))
        if (line.startsWith(key))
            value = pyStrip(line.mid(key.size()));
    return value != u"off"_s;
}

QString commandRepr(const QStringList &args)
{
    QStringList quoted;
    for (const QString &a : args)
        quoted << pyRepr(a);
    return u"["_s + quoted.join(u", "_s) + u"]"_s;
}

std::optional<QString> usbguard(const QStringList &args)
{
    const QStringList command = QStringList{u"usbguard"_s} + args;
    QProcess p;
    // subprocess.run left stdin alone and captured stderr only to drop it.
    p.setInputChannelMode(QProcess::ForwardedInputChannel);
    QElapsedTimer clock;
    clock.start();
    p.start(u"usbguard"_s, args);
    if (!p.waitForStarted(-1)) {
        const int err = QStandardPaths::findExecutable(u"usbguard"_s).isEmpty() ? ENOENT : EACCES;
        log({u"usbguard"_s, args.join(u' '), u"failed:"_s, osError(err, u"usbguard"_s)});
        return std::nullopt;
    }
    if (!p.waitForFinished(qMax<qint64>(0, 15000 - clock.elapsed()))) {
        p.kill();
        p.waitForFinished(-1);
        log({u"usbguard"_s, args.join(u' '), u"failed:"_s,
             u"Command '%1' timed out after 15 seconds"_s.arg(commandRepr(command))});
        return std::nullopt;
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return std::nullopt;
    QString out = QString::fromUtf8(p.readAllStandardOutput());
    out.replace(u"\r\n"_s, u"\n"_s);
    out.replace(u'\r', u'\n');
    return out;
}

QString field(const QString &rule, const QString &name)
{
    static QHash<QString, std::pair<QRegularExpression, QRegularExpression>> cache;
    auto it = cache.find(name);
    if (it == cache.end())
        it = cache.insert(name, {QRegularExpression(u"\\b%1 \"((?:[^\"\\\\]|\\\\.)*)\""_s.arg(name), RE),
                                 QRegularExpression(u"\\b%1 (\\S+)"_s.arg(name), RE)});
    QRegularExpressionMatch m = it->first.match(rule);
    if (!m.hasMatch())
        m = it->second.match(rule);
    return m.hasMatch() ? m.captured(1) : QString();
}

using Identity = QStringList;

Identity identity(const QString &rule)
{
    return {field(rule, u"id"_s), field(rule, u"serial"_s), field(rule, u"name"_s), field(rule, u"via-port"_s)};
}

// On a port the firmware marks as wired in or not reachable from outside:
// a laptop's touchscreen, fingerprint reader, camera or Bluetooth. These
// drop off and come back on every wake from sleep, sometimes too late to be
// among the devices noted at the lock, and nobody can plug anything into
// those ports without opening the PC.
bool internal(const QString &rule)
{
    const QString type = field(rule, u"with-connect-type"_s);
    return type == u"hardwired"_s || type == u"not used"_s;
}

// Security keys added in Settings > Accounts > Sign-in options unlock the
// locked screen, so they must get through while it is locked, on any port.
// settings-security-keys notes each key's USBGuard descriptor hash here.
QSet<QString> securityKeyHashes()
{
    QSet<QString> hashes;
    QFile file(root + u"/etc/wildos/security-keys/keys.json"_s);
    if (!file.open(QIODevice::ReadOnly))
        return hashes;
    const QJsonArray keys = QJsonDocument::fromJson(file.readAll()).object().value(u"keys"_s).toArray();
    for (const QJsonValue &key : keys) {
        const QString hash = key.toObject().value(u"usb_hash"_s).toString();
        if (!hash.isEmpty())
            hashes.insert(hash);
    }
    return hashes;
}

struct Device {
    QString num;
    QString target;
    QString rule;
};

std::optional<QList<Device>> devices()
{
    const auto out = usbguard({u"list-devices"_s});
    if (!out)
        return std::nullopt;
    QList<Device> found;
    for (const QString &line : splitLines(*out)) {
        const auto m = DEVICE.match(pyStrip(line));
        if (m.hasMatch())
            found.append({m.captured(1), m.captured(2), m.captured(3)});
    }
    return found;
}

QString configuredPolicy()
{
    const QString key = u"InsertedDevicePolicy="_s;
    for (const QString &line : fileLines(USBGUARD_CONF).value_or(QStringList())) {
        if (line.startsWith(key)) {
            const QString value = pyStrip(line.mid(key.size()));
            return value.isEmpty() ? u"apply-policy"_s : value;
        }
    }
    return u"apply-policy"_s;
}

QString joinPath(const QString &a, const QString &b)
{
    if (b.startsWith(u'/') || a.isEmpty())
        return b;
    return a.endsWith(u'/') ? a + b : a + u'/' + b;
}

// os.path.realpath() without strict: links are followed as far as they go
// and whatever does not exist is kept as written, so a missing port still
// gives a path to report in the error.
std::pair<QString, bool> joinRealpath(QString path, QString rest, QHash<QString, std::optional<QString>> &seen)
{
    if (rest.startsWith(u'/')) {
        rest = rest.mid(1);
        path = u"/"_s;
    }
    while (!rest.isEmpty()) {
        const qsizetype slash = rest.indexOf(u'/');
        const QString name = slash < 0 ? rest : rest.left(slash);
        rest = slash < 0 ? QString() : rest.mid(slash + 1);
        if (name.isEmpty() || name == u"."_s)
            continue;
        if (name == u".."_s) {
            if (!path.isEmpty()) {
                const qsizetype i = path.lastIndexOf(u'/') + 1;
                QString head = path.left(i);
                const QString tail = path.mid(i);
                if (!head.isEmpty() && head != QString(head.size(), u'/'))
                    while (head.endsWith(u'/'))
                        head.chop(1);
                path = head;
                if (tail == u".."_s)
                    path = joinPath(joinPath(path, u".."_s), u".."_s);
            } else {
                path = u".."_s;
            }
            continue;
        }
        const QString newpath = joinPath(path, name);
        struct stat st;
        const bool isLink = ::lstat(QFile::encodeName(newpath).constData(), &st) == 0 && S_ISLNK(st.st_mode);
        if (!isLink) {
            path = newpath;
            continue;
        }
        if (seen.contains(newpath)) {
            if (const auto known = seen.value(newpath)) {
                path = *known;
                continue;
            }
            return {joinPath(newpath, rest), false};
        }
        seen.insert(newpath, std::nullopt);
        char target[PATH_MAX];
        const ssize_t n = ::readlink(QFile::encodeName(newpath).constData(), target, sizeof target);
        const QString link = n < 0 ? QString() : QFile::decodeName(QByteArray(target, n));
        bool ok;
        std::tie(path, ok) = joinRealpath(path, link, seen);
        if (!ok)
            return {joinPath(path, rest), false};
        seen.insert(newpath, path);
    }
    return {path, true};
}

QString pyRealpath(const QString &path)
{
    QHash<QString, std::optional<QString>> seen;
    return joinRealpath(QString(), path, seen).first;
}

// open(path, "w") and a write: an error opening names the file, one from
// the write itself (which Python only sees when the file closes) does not.
QString writeText(const QString &path, const QByteArray &text)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0)
        return osError(errno, path);
    qsizetype done = 0;
    while (done < text.size()) {
        const ssize_t n = ::write(fd, text.constData() + done, text.size() - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            const int err = errno;
            ::close(fd);
            return osError(err);
        }
        done += n;
    }
    if (::close(fd) < 0)
        return osError(errno);
    return {};
}

void writeQuietly(const QString &path, const QByteArray &text)
{
    const QString error = writeText(path, text);
    if (!error.isEmpty())
        log({u"could not write"_s, path, error});
}

// Ports switched off by reconnect() and not yet back on. Stopping must not
// leave one off, or the device on it stays dead until it is replugged.
QStringList pendingPorts;

// Disconnects and reconnects the device on PORT without touching it, so the
// kernel announces it again and USBGuard decides afresh.
void reconnect(const QString &port)
{
    if (!PORT.match(port).hasMatch())
        return;
    // The port's own folder: the device's goes away once it is disconnected.
    const QString sw = pyRealpath(u"%1/%2/port"_s.arg(USB_DEVICES, port)) + u"/disable"_s;
    const QString error = writeText(sw, "1");
    if (!error.isEmpty()) {
        log({u"could not reconnect"_s, port, error});
        return;
    }
    pendingPorts.append(sw);
    QTimer::singleShot(500, Qt::PreciseTimer, qApp, [sw] {
        if (pendingPorts.removeOne(sw))
            writeQuietly(sw, "0");
    });
}

// Python's bool() for the values a D-Bus property can hold here.
bool truthy(const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::Bool:
        return v.toBool();
    case QMetaType::UChar: case QMetaType::Short: case QMetaType::UShort: case QMetaType::Int:
    case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
        return v.toLongLong() != 0;
    case QMetaType::Double:
        return v.toDouble() != 0;
    case QMetaType::QString:
        return !v.toString().isEmpty();
    default:
        return v.isValid();
    }
}

class Watcher : public QObject
{
    Q_OBJECT

public:
    explicit Watcher(const QDBusConnection &bus)
        : m_bus(bus)
    {
        m_timer.setInterval(POLL * 1000);
        m_timer.setTimerType(Qt::VeryCoarseTimer);
        connect(&m_timer, &QTimer::timeout, this, &Watcher::tick);
        m_bus.connect(LOGIN1, QString(), PROPERTIES, u"PropertiesChanged"_s, this, SLOT(changed(QDBusMessage)));
        check();
    }

    bool locked() const { return m_locked; }

    void unlock()
    {
        m_locked = false;
        m_timer.stop();
        usbguard({u"set-parameter"_s, u"InsertedDevicePolicy"_s, m_restore.isEmpty() ? configuredPolicy() : m_restore});
        log({u"signed in again: USB devices follow the usual policy"_s});
        for (const Device &d : devices().value_or(QList<Device>())) {
            const QString port = field(d.rule, u"via-port"_s);
            if (d.target != u"allow"_s && m_arrived.contains(port))
                reconnect(port);
        }
        m_arrived.clear();
    }

private Q_SLOTS:
    void changed(const QDBusMessage &message)
    {
        const QVariantList args = message.arguments();
        if (args.size() != 3)
            return;
        const auto arg = args.at(1).value<QDBusArgument>();
        if (arg.currentSignature() != u"a{sv}"_s)
            return;
        const QVariantMap props = qdbus_cast<QVariantMap>(arg);
        if (props.contains(u"LockedHint"_s) || props.contains(u"ActiveSession"_s) || props.contains(u"Active"_s))
            check();
    }

private:
    std::optional<QVariant> get(const QString &path, const QString &iface, const QString &prop)
    {
        QDBusMessage call = QDBusMessage::createMethodCall(LOGIN1, path, PROPERTIES, u"Get"_s);
        call << iface << prop;
        const QDBusMessage reply = m_bus.call(call, QDBus::Block, 3000);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != u"v"_s)
            return std::nullopt;
        return reply.arguments().at(0).value<QDBusVariant>().variant();
    }

    // The person at seat0 has their screen locked. The sign-in screen is not
    // a lock: someone may need a keyboard to sign in.
    bool screenLocked()
    {
        const auto active = get(u"/org/freedesktop/login1/seat/seat0"_s, u"org.freedesktop.login1.Seat"_s,
                                u"ActiveSession"_s);
        if (!active || !active->canConvert<QDBusArgument>())
            return false;
        const auto arg = active->value<QDBusArgument>();
        if (arg.currentSignature() != u"(so)"_s)
            return false;
        QString id;
        QDBusObjectPath path;
        arg.beginStructure();
        arg >> id >> path;
        arg.endStructure();
        const QString session = path.path();
        if (session.isEmpty() || session == u"/"_s)
            return false;
        const auto cls = get(session, u"org.freedesktop.login1.Session"_s, u"Class"_s);
        if (!cls || cls->typeId() != QMetaType::QString || cls->toString() != u"user"_s)
            return false;
        const auto hint = get(session, u"org.freedesktop.login1.Session"_s, u"LockedHint"_s);
        return hint && truthy(*hint);
    }

    void check()
    {
        const bool locked = screenLocked() && storeOn();
        if (locked && !m_locked)
            lock();
        else if (!locked && m_locked)
            unlock();
    }

    void lock()
    {
        const auto present = devices();
        if (!present)
            return;
        m_known.clear();
        for (const Device &d : *present)
            if (d.target == u"allow"_s)
                m_known.insert(identity(d.rule));
        m_arrived.clear();
        const QString current = pyStrip(usbguard({u"get-parameter"_s, u"InsertedDevicePolicy"_s}).value_or(QString()));
        m_restore = !current.isEmpty() && current != u"block"_s ? current : configuredPolicy();
        if (!usbguard({u"set-parameter"_s, u"InsertedDevicePolicy"_s, u"block"_s})) {
            log({u"USBGuard did not take the lock policy"_s});
            return;
        }
        m_locked = true;
        // USBGuard says nothing over IPC that would wake this, so the
        // devices are looked at every couple of seconds, only while locked.
        m_timer.start();
        log({u"screen locked: new USB devices are held back"_s});
    }

    void tick()
    {
        const QSet<QString> keys = securityKeyHashes();
        for (const Device &d : devices().value_or(QList<Device>())) {
            if (d.target == u"allow"_s)
                continue;
            if (m_known.contains(identity(d.rule)) || internal(d.rule) || keys.contains(field(d.rule, u"hash"_s)))
                usbguard({u"allow-device"_s, d.num});
            else
                m_arrived.insert(field(d.rule, u"via-port"_s));
        }
    }

    QDBusConnection m_bus;
    bool m_locked = false;
    QSet<Identity> m_known;
    QSet<QString> m_arrived;
    QString m_restore;
    QTimer m_timer;
};

// Python moved a plain C locale to C.UTF-8 in its own environment (PEP 538),
// so the usbguard calls inherited that. Doing the same keeps them as they
// were and spares the journal Qt's warning about a non-UTF-8 locale.
void coerceLocale()
{
    const char *all = getenv("LC_ALL");
    if (all && *all)
        return;
    const char *ctype = setlocale(LC_CTYPE, "");
    if (!ctype || strcmp(ctype, "C") != 0)
        return;
    for (const char *target : {"C.UTF-8", "C.utf8", "UTF-8"}) {
        setenv("LC_CTYPE", target, 1);
        if (setlocale(LC_CTYPE, ""))
            return;
    }
    unsetenv("LC_CTYPE");
}

int signalPipe[2];

void onSignal(int)
{
    const char c = 0;
    [[maybe_unused]] const auto n = ::write(signalPipe[1], &c, 1);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1) {
        fputs("usage: wildos-usb-lock\n", stderr);
        return 2;
    }
    coerceLocale();
    QCoreApplication app(argc, argv);
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        fprintf(stderr, "could not connect to the system bus: %s\n", qPrintable(bus.lastError().message()));
        return 1;
    }
    Watcher watcher(bus);

    // A handler rather than a blocked signal, so usbguard children start
    // with SIGTERM as normal.
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, signalPipe) != 0)
        return 1;
    struct sigaction sa = {};
    sa.sa_handler = onSignal;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    ::sigaction(SIGTERM, &sa, nullptr);
    QSocketNotifier notifier(signalPipe[0], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        char c;
        [[maybe_unused]] const auto n = ::read(signalPipe[0], &c, 1);
        if (watcher.locked())
            watcher.unlock();
        if (!pendingPorts.isEmpty()) {
            QThread::msleep(500);
            for (const QString &sw : std::as_const(pendingPorts))
                writeQuietly(sw, "0");
        }
        app.quit();
    });
    return app.exec();
}

#include "main.moc"
