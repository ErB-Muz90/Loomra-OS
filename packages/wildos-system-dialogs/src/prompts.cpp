#include "prompts.h"

#include "clockformat.h"

#include <KConfigGroup>
#include <KService>
#include <KSharedConfig>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <csignal>
#include <cstddef>
#include <cstring>
#include <memory>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
const QString upower = QStringLiteral("org.freedesktop.UPower");
const QString displayDevice = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString upowerDevice = QStringLiteral("org.freedesktop.UPower.Device");
const QString profileService = QStringLiteral("org.kde.Solid.PowerManagement");
const QString profilePath = QStringLiteral("/org/kde/Solid/PowerManagement/Actions/PowerProfile");
const QString profileInterface = QStringLiteral("org.kde.Solid.PowerManagement.Actions.PowerProfile");
const QString rebootRequired = QStringLiteral("/run/reboot-required");
const QString preparedUpdate = QStringLiteral("/var/lib/PackageKit/prepared-update");
constexpr int snoozeHours = 4;
constexpr int warningSeconds = 60;
// A restart picked for a time the computer slept through is not made
// later without asking again.
constexpr int lateMinutes = 30;
// After the 32-bit prompt closes, further requests are dropped for this
// long, so a launcher that retries in a loop raises it once.
constexpr int compat32QuietMinutes = 5;
const QString compat32Helper = QStringLiteral("/usr/libexec/wildos/settings-32bit");
const QString compat32Choice = QStringLiteral("/etc/wildos/32bit");
const QString gameReadyHelper = QStringLiteral("/usr/libexec/wildos/settings-game-ready");

// Windows' low and reserve battery levels. The battery saver level and
// the critical one are powerdevil's, set in Settings.
constexpr int lowLevel = 10;
constexpr int reserveLevel = 7;

// A sound from the scheme chosen in Settings, as Settings previews them:
// straight through PipeWire, since canberra-gtk-play follows GTK's sound
// theme rather than KDE's. The freedesktop theme fills in what a scheme
// lacks.
void playSound(const QString &name)
{
    const KConfigGroup sounds = KSharedConfig::openConfig(QStringLiteral("kdeglobals"))->group(QStringLiteral("Sounds"));
    if (!sounds.readEntry("Enable", true)) {
        return;
    }
    const QString theme = sounds.readEntry("Theme", QStringLiteral("ocean"));
    QString file;
    for (const QString &dir : {theme, QStringLiteral("freedesktop")}) {
        file = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("sounds/%1/stereo/%2.oga").arg(dir, name));
        if (!file.isEmpty()) {
            break;
        }
    }
    if (file.isEmpty()) {
        return;
    }
    const QString player = !QStandardPaths::findExecutable(QStringLiteral("pw-play")).isEmpty() ? QStringLiteral("pw-play") : QStringLiteral("paplay");
    QProcess::startDetached(player, {file});
}

// UPower's states: 2 discharging, 6 pending discharge.
bool discharging(uint state)
{
    return state == 2 || state == 6;
}

QString profileCall(const QString &method, const QVariantList &args = {})
{
    auto message = QDBusMessage::createMethodCall(profileService, profilePath, profileInterface, method);
    message.setArguments(args);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 1500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    const QVariant value = reply.arguments().constFirst();
    return value.canConvert<QStringList>() && value.typeId() == QMetaType::QStringList ? value.toStringList().join(QLatin1Char(',')) : value.toString();
}

QDateTime bootTime()
{
    QFile uptime(QStringLiteral("/proc/uptime"));
    if (!uptime.open(QIODevice::ReadOnly)) {
        return {};
    }
    const double seconds = QString::fromLatin1(uptime.readAll()).section(QLatin1Char(' '), 0, 0).toDouble();
    return QDateTime::currentDateTime().addMSecs(-qint64(seconds * 1000));
}

KConfigGroup restartConfig()
{
    return KSharedConfig::openConfig(Prompts::configFile())->group(QStringLiteral("Restart"));
}

// Settings > Updates' pause and active hours (wildos-settings
// updateschedule.h and updates-background read the same files).
KConfigGroup systemGroup(const QString &path, const QString &name)
{
    KSharedConfigPtr config = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
    config->reparseConfiguration();
    return config->group(name);
}

bool parseHours(const QString &text, int *start, int *end)
{
    static const QRegularExpression pattern(QStringLiteral("^\\s*(\\d{1,2})-(\\d{1,2})\\s*$"));
    const auto match = pattern.match(text);
    if (!match.hasMatch()) {
        return false;
    }
    const int s = match.captured(1).toInt();
    const int e = match.captured(2).toInt();
    if (s > 23 || e > 23 || s == e) {
        return false;
    }
    *start = s;
    *end = e;
    return true;
}

// The restart prompt does not come up by itself while updates are paused,
// nor inside active hours (08:00 to 17:00 unless changed, or the hours
// learned from when the PC is used); it waits for them to end, as Windows
// waits to restart. A time the person picked still stands.
bool quietForUpdates(const QDateTime &now)
{
    const KConfigGroup schedule = systemGroup(QStringLiteral("/etc/wildos/updates-schedule"), QStringLiteral("Updates"));
    if (schedule.readEntry("PausedUntil", qint64(0)) > now.toSecsSinceEpoch()) {
        return true;
    }
    int start = 8;
    int end = 17;
    const QString chosen = schedule.readEntry("ActiveHours", QString()).trimmed();
    if (chosen == QLatin1String("auto")) {
        const KConfigGroup learned = systemGroup(QStringLiteral("/var/lib/wildos/active-hours"), QStringLiteral("Learned"));
        if (learned.readEntry("Samples", 0) >= 48) {
            parseHours(learned.readEntry("Start", QString()) + QLatin1Char('-') + learned.readEntry("End", QString()), &start, &end);
        }
    } else {
        parseHours(chosen, &start, &end);
    }
    const int hour = now.time().hour();
    return start < end ? hour >= start && hour < end : hour >= start || hour < end;
}

// "Tonight at 23:00", "Tomorrow at 12:00", in the regional format chosen in
// Settings, on the 12 or 24-hour clock if one is chosen there.
QString describe(const QDateTime &when, const QDateTime &now)
{
    const QString time = ClockFormat::time(when.time());
    const int days = now.date().daysTo(when.date());
    const bool night = when.time().hour() >= 18 || when.time().hour() < 5;
    if (days == 0) {
        return night ? QCoreApplication::translate("Prompts", "Tonight at %1").arg(time) : QCoreApplication::translate("Prompts", "Today at %1").arg(time);
    }
    if (days == 1 && when.time().hour() < 5) {
        return QCoreApplication::translate("Prompts", "Tonight at %1").arg(time);
    }
    if (days == 1) {
        return QCoreApplication::translate("Prompts", "Tomorrow at %1").arg(time);
    }
    // The day's name in the display language chosen in Settings, which is
    // the first of uiLanguages (English when none is chosen).
    const QString language = QLocale::system().uiLanguages().value(0);
    const QLocale names = language.isEmpty() || language == QLatin1String("C") || language.startsWith(QLatin1String("en"))
        ? QLocale(QLocale::English, QLocale::UnitedKingdom)
        : QLocale(language);
    return QCoreApplication::translate("Prompts", "%1 at %2").arg(names.toString(when.date(), QStringLiteral("dddd")), time);
}

QByteArray readSmall(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(4096).trimmed() : QByteArray();
}

bool strictProtection()
{
    const QByteArray level = readSmall(QStringLiteral("/etc/wildos/protection-level"));
    return level == "strict" || level == "maximum";
}

// Steam and 32-bit apps as the game card shows it: off, locked, pending
// (chosen, on from the next start-up) or on. The kernel takes the last
// ia32_emulation= it was started with, as Settings reads it.
QString gameState32bit()
{
    if (strictProtection()) {
        return QStringLiteral("locked");
    }
    if (!QFileInfo::exists(compat32Choice)) {
        return QStringLiteral("off");
    }
    QByteArray setting;
    for (const QByteArray &word : readSmall(QStringLiteral("/proc/cmdline")).simplified().split(' ')) {
        if (word.startsWith("ia32_emulation=")) {
            setting = word.mid(15);
        }
    }
    static const QList<QByteArray> off{"0", "n", "N", "no", "off", "false"};
    return off.contains(setting) ? QStringLiteral("pending") : QStringLiteral("on");
}

// What anti-cheat-check (wildos-settings) calls ptrace and service: a
// program may watch the programs it started (now, or from the next
// start-up), and Easy Anti-Cheat's service is installed for this account.
bool watchingAllowedNow()
{
    const QByteArray scope = readSmall(QStringLiteral("/proc/sys/kernel/yama/ptrace_scope"));
    return !scope.isEmpty() && scope != "3";
}

bool watchingSet()
{
    static const QRegularExpression set(QStringLiteral("ptrace_scope\\s*=\\s*[012]\\b"));
    return watchingAllowedNow()
        || set.match(QString::fromUtf8(readSmall(QStringLiteral("/etc/sysctl.d/30_security-misc_ptrace-disable.conf")))).hasMatch();
}

bool antiCheatServiceInstalled()
{
    return QFileInfo::exists(QStringLiteral("/usr/local/bin/easyanticheat_eos"))
        && QFileInfo::exists(QStringLiteral("/usr/lib/systemd/system/easyanticheat_eos.socket"))
        && QFileInfo::exists(QStringLiteral("/var/lib/easyanticheat_eos/authorizedusers/%1").arg(::getuid()));
}

KConfigGroup keyboardAccess()
{
    // Settings and the lock screen change this file too, so nothing cached
    // is trusted.
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("kaccessrc"), KConfig::NoGlobals);
    config->reparseConfiguration();
    return config->group(QStringLiteral("Keyboard"));
}

// As Settings' sticky keys switch does it (AccessCore::setStickyKeys): KWin
// follows the file as it changes, and kaccess, started again, rereads it
// for X11 apps under Xwayland.
void setStickyKeys(bool on)
{
    KConfigGroup group = keyboardAccess();
    group.writeEntry("StickyKeys", on, KConfig::Notify);
    group.sync();
    if (!QStandardPaths::findExecutable(QStringLiteral("kaccess")).isEmpty()) {
        QProcess::startDetached(QStringLiteral("kaccess"), {});
    }
}

// Plasma's restart path first, so open apps get the chance to save. It is
// started by D-Bus on demand, so it is called rather than looked for, and
// its reply (which only comes once every app has closed) is not waited on.
// logind restarts the computer only if Plasma's path answers with an error.
void rebootGracefully()
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"), QStringLiteral("org.kde.Shutdown"),
                                                  QStringLiteral("logoutAndReboot"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 600000), qApp);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, qApp, [watcher] {
        watcher->deleteLater();
        const QDBusError::ErrorType error = watcher->error().type();
        if (!watcher->isError() || (error != QDBusError::ServiceUnknown && error != QDBusError::UnknownObject
                                    && error != QDBusError::UnknownMethod && error != QDBusError::UnknownInterface)) {
            return;
        }
        auto fallback = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                       QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Reboot"));
        fallback << true;
        QDBusConnection::systemBus().asyncCall(fallback);
    });
}
}

Prompts::Prompts(QObject *parent)
    : QObject(parent)
{
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdown <= 0) {
            m_countdownTimer.stop();
            m_countdown = 0;
            restartNow();
        }
        Q_EMIT countdownChanged();
    });
    // Connected once here: Qt 6 refuses Qt::UniqueConnection for a lambda,
    // which left the minute before Windows apps' work is kept never ending.
    m_shutdownTimer.setInterval(1000);
    connect(&m_shutdownTimer, &QTimer::timeout, this, [this] {
        if (--m_countdown <= 0) {
            answerWindowsShutdown(QStringLiteral("keep"));
        }
        Q_EMIT countdownChanged();
    });
}

void Prompts::show(const QString &kind)
{
    m_showing = kind;
    Q_EMIT infoChanged();
    Q_EMIT showingChanged();
}

void Prompts::dismiss()
{
    if (m_showing == QLatin1String("restart")) {
        notNow();
        return;
    }
    if (m_showing == QLatin1String("compat32")) {
        m_compat32QuietUntil = QDateTime::currentDateTime().addSecs(compat32QuietMinutes * 60);
    }
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_oneShot) {
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    }
}

void Prompts::watch()
{
    QDBusConnection::systemBus().connect(upower, displayDevice, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
                                         SLOT(upowerChanged(QString, QVariantMap, QStringList)));
    readBattery();

    // A restart set before signing out still stands after signing in; one
    // set before the computer last started has happened.
    const QDateTime setAt = QDateTime::fromString(restartConfig().readEntry("SetAt", QString()), Qt::ISODate);
    if (scheduled().isValid() && (!setAt.isValid() || setAt < bootTime())) {
        setScheduled({});
    }
    m_snoozedUntil = QDateTime::currentDateTime().addSecs(120);
    m_restartCheck.setInterval(30 * 1000);
    connect(&m_restartCheck, &QTimer::timeout, this, &Prompts::checkRestart);
    m_restartCheck.start();
    listen32bit();
}

// One datagram per attempt from 32bit-blocked: "program\napp id". The
// socket's name carries this user's uid, and the kernel's record of who
// sent each message is checked as well, so another account cannot raise a
// prompt here.
void Prompts::listen32bit()
{
    const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        return;
    }
    const int on = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_PASSCRED, &on, sizeof on);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const QByteArray name = "wildos-32bit-" + QByteArray::number(::getuid());
    memcpy(addr.sun_path + 1, name.constData(), size_t(name.size()));
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), socklen_t(offsetof(sockaddr_un, sun_path) + 1 + name.size())) != 0) {
        ::close(fd);
        return;
    }
    m_compat32Socket = fd;
    auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &Prompts::read32bit);
}

void Prompts::read32bit()
{
    for (;;) {
        char buffer[1024];
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(ucred))];
        iovec iov{buffer, sizeof buffer};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof control;
        const ssize_t n = ::recvmsg(m_compat32Socket, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0) {
            return;
        }
        bool mine = false;
        for (cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS) {
                ucred cred;
                memcpy(&cred, CMSG_DATA(c), sizeof cred);
                mine = cred.uid == ::getuid();
            }
        }
        if (!mine) {
            continue;
        }
        const QString text = QString::fromUtf8(buffer, int(n));
        ask32bit(text.section(QLatin1Char('\n'), 0, 0), text.section(QLatin1Char('\n'), 1, 1));
    }
}

QString Prompts::state32bit() const
{
    QFile level(QStringLiteral("/etc/wildos/protection-level"));
    const QByteArray value = level.open(QIODevice::ReadOnly) ? level.readAll().trimmed() : QByteArray();
    if (value == "strict" || value == "maximum") {
        return QStringLiteral("locked");
    }
    return QFileInfo::exists(compat32Choice) ? QStringLiteral("pending") : QStringLiteral("off");
}

void Prompts::ask32bit(const QString &program, const QString &appId)
{
    // Another prompt already on screen matters more, and one 32-bit prompt
    // is enough for a while.
    if (!m_showing.isEmpty() || (m_compat32QuietUntil.isValid() && QDateTime::currentDateTime() < m_compat32QuietUntil)) {
        return;
    }
    // Inside a Flatpak the program is one of the app's files; the app's own
    // name is the one people know.
    QString name = QFileInfo(program).fileName();
    QString icon;
    if (!appId.isEmpty()) {
        if (const KService::Ptr service = KService::serviceByDesktopName(appId)) {
            name = service->name();
            icon = service->icon();
        }
    }
    m_info = {
        {QStringLiteral("appName"), name.left(80)},
        {QStringLiteral("iconName"), icon},
        {QStringLiteral("mode"), state32bit()},
    };
    show(QStringLiteral("compat32"));
}

void Prompts::turnOn32bit()
{
    const QString mode = m_info.value(QStringLiteral("mode")).toString();
    if (m_demo) {
        dismiss();
        return;
    }
    if (mode == QLatin1String("locked")) {
        QProcess::startDetached(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), QStringLiteral("privacy")});
        dismiss();
        return;
    }
    if (mode == QLatin1String("pending")) {
        m_compat32QuietUntil = QDateTime::currentDateTime().addSecs(compat32QuietMinutes * 60);
        restartNow();
        return;
    }
    if (m_info.value(QStringLiteral("busy")).toBool()) {
        return;
    }
    m_info.insert(QStringLiteral("busy"), true);
    m_info.remove(QStringLiteral("error"));
    Q_EMIT infoChanged();
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        process->deleteLater();
        if (m_showing != QLatin1String("compat32")) {
            return;
        }
        m_info.insert(QStringLiteral("busy"), false);
        if (code == 0) {
            m_compat32QuietUntil = QDateTime::currentDateTime().addSecs(compat32QuietMinutes * 60);
            restartNow();
            return;
        }
        // A cancelled password changes nothing; the card stays so it can be
        // tried again or put away. Code 3: the protection level was raised
        // meanwhile, which the card now says.
        m_info.insert(QStringLiteral("mode"), state32bit());
        if (code != 3 && code != 126 && code != 127) {
            m_info.insert(QStringLiteral("error"), tr("32-bit apps could not be turned on."));
        }
        Q_EMIT infoChanged();
    });
    process->start(QStringLiteral("pkexec"), {compat32Helper, QStringLiteral("on")});
}

void Prompts::askGameReady(const QString &launcher, const QString &desktopId, const QDBusMessage &reply)
{
    QString answer;
    if (!QFileInfo::exists(gameReadyHelper)) {
        answer = QStringLiteral("unavailable");
    } else {
        const QString compat = gameState32bit();
        const bool compatDone = compat == QLatin1String("on") || compat == QLatin1String("pending");
        if (compatDone && watchingSet() && antiCheatServiceInstalled()) {
            answer = QStringLiteral("ready");
        } else if (!m_showing.isEmpty()) {
            // The launcher stays unoffered and wildos-game-launchers asks
            // again once this prompt has gone.
            answer = QStringLiteral("busy");
        } else {
            showGameReady(launcher, desktopId);
            answer = QStringLiteral("shown");
        }
    }
    QDBusConnection::sessionBus().send(reply.createReply(answer));
}

void Prompts::showGameReady(const QString &launcher, const QString &desktopId)
{
    // The launcher's own name and icon once Plasma's list of apps has it;
    // a Flatpak installed a moment ago may not be in it yet.
    static const QHash<QString, std::pair<QString, QString>> known{
        {QStringLiteral("steam"), {QStringLiteral("Steam"), QStringLiteral("com.valvesoftware.Steam")}},
        {QStringLiteral("heroic"), {QStringLiteral("Heroic Games Launcher"), QStringLiteral("com.heroicgameslauncher.hgl")}},
        {QStringLiteral("lutris"), {QStringLiteral("Lutris"), QStringLiteral("net.lutris.Lutris")}},
    };
    auto [name, icon] = known.value(launcher);
    if (!desktopId.isEmpty()) {
        if (const KService::Ptr service = KService::serviceByDesktopName(desktopId)) {
            if (!service->name().isEmpty()) {
                name = service->name();
            }
            if (!service->icon().isEmpty()) {
                icon = service->icon();
            }
        }
    }
    m_info = {
        {QStringLiteral("launcherName"), name.left(60)},
        {QStringLiteral("iconName"), icon},
        {QStringLiteral("compat"), gameState32bit()},
        {QStringLiteral("antiCheat"), watchingSet() && antiCheatServiceInstalled() ? QStringLiteral("on") : QStringLiteral("off")},
        {QStringLiteral("antiCheatRestart"), !watchingAllowedNow()},
        {QStringLiteral("stage"), QStringLiteral("ask")},
    };
    show(QStringLiteral("gameready"));
}

void Prompts::turnOnGameReady(bool compat, bool antiCheat)
{
    if (m_info.value(QStringLiteral("stage")).toString() != QLatin1String("ask") || (!compat && !antiCheat)) {
        return;
    }
    if (m_demo) {
        m_info.insert(QStringLiteral("stage"), QStringLiteral("done"));
        m_info.insert(QStringLiteral("turnedOn32bit"), compat);
        m_info.insert(QStringLiteral("turnedOnAntiCheat"), antiCheat);
        m_info.insert(QStringLiteral("restartDue"), true);
        Q_EMIT infoChanged();
        return;
    }
    QStringList parts;
    if (compat) {
        parts << QStringLiteral("32bit");
    }
    if (antiCheat) {
        parts << QStringLiteral("anticheat");
    }
    m_info.insert(QStringLiteral("stage"), QStringLiteral("working"));
    m_info.remove(QStringLiteral("step"));
    m_info.remove(QStringLiteral("error"));
    Q_EMIT infoChanged();

    auto *process = new QProcess(this);
    auto failed = std::make_shared<QHash<QString, int>>();
    auto restart = std::make_shared<bool>(false);
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process, failed, restart] {
        while (process->canReadLine()) {
            const QString line = QString::fromUtf8(process->readLine()).trimmed();
            const QStringList words = line.split(QLatin1Char(' '));
            if (words.value(0) == QLatin1String("step") && m_showing == QLatin1String("gameready")) {
                const QString part = words.value(1);
                QString step;
                if (part == QLatin1String("32bit")) {
                    step = tr("Turning on Steam and 32-bit games. This can take a minute or two.");
                } else if (part == QLatin1String("ptrace")) {
                    step = tr("Turning on anti-cheat support. This can take a minute or two.");
                } else if (part == QLatin1String("service")) {
                    step = tr("Installing Easy Anti-Cheat from Epic");
                }
                m_info.insert(QStringLiteral("step"), step);
                Q_EMIT infoChanged();
            } else if (words.value(0) == QLatin1String("failed")) {
                failed->insert(words.value(1), words.value(2).toInt());
            } else if (line == QLatin1String("restart")) {
                *restart = true;
            }
        }
    });
    connect(process, &QProcess::finished, this, [this, process, compat, antiCheat, failed, restart](int code) {
        process->deleteLater();
        if (m_showing != QLatin1String("gameready")) {
            return;
        }
        m_info.remove(QStringLiteral("step"));
        m_info.insert(QStringLiteral("compat"), gameState32bit());
        // A cancelled password changes nothing; the card stays as it was.
        if (code == 126 || code == 127) {
            m_info.insert(QStringLiteral("stage"), QStringLiteral("ask"));
            Q_EMIT infoChanged();
            return;
        }
        QStringList errors;
        if (failed->contains(QStringLiteral("32bit"))) {
            errors << (failed->value(QStringLiteral("32bit")) == 3 ? tr("Strict and Maximum protection keep 32-bit games off.")
                                                                    : tr("Steam and 32-bit games could not be turned on. Try again in Settings > Gaming."));
        }
        if (failed->contains(QStringLiteral("ptrace"))) {
            errors << tr("Anti-cheat support could not be turned on. Try again in Settings > Gaming > Anti-cheat.");
        } else if (failed->value(QStringLiteral("service")) == 6) {
            errors << tr("Easy Anti-Cheat could not be downloaded from Epic. Check the internet connection and try again in Settings > Gaming > Anti-cheat.");
        } else if (failed->contains(QStringLiteral("service"))) {
            errors << tr("Easy Anti-Cheat could not be installed. Try again in Settings > Gaming > Anti-cheat.");
        }
        if (code != 0 && failed->isEmpty()) {
            errors << tr("Nothing could be turned on. Try again in Settings > Gaming.");
        }
        const bool did32bit = compat && code != 2 && !failed->contains(QStringLiteral("32bit"));
        const bool didAntiCheat = antiCheat && code != 2 && !failed->contains(QStringLiteral("ptrace")) && !failed->contains(QStringLiteral("service"));
        const bool watchingWaits = m_info.value(QStringLiteral("antiCheatRestart")).toBool();
        m_info.insert(QStringLiteral("error"), errors.join(QLatin1Char(' ')));
        if (!did32bit && !didAntiCheat) {
            m_info.insert(QStringLiteral("antiCheat"), watchingSet() && antiCheatServiceInstalled() ? QStringLiteral("on") : QStringLiteral("off"));
            m_info.insert(QStringLiteral("stage"), QStringLiteral("ask"));
        } else {
            m_info.insert(QStringLiteral("stage"), QStringLiteral("done"));
            m_info.insert(QStringLiteral("turnedOn32bit"), did32bit);
            m_info.insert(QStringLiteral("turnedOnAntiCheat"), didAntiCheat);
            m_info.insert(QStringLiteral("restartDue"), *restart || did32bit || (didAntiCheat && watchingWaits));
        }
        Q_EMIT infoChanged();
    });
    process->start(QStringLiteral("pkexec"), QStringList{gameReadyHelper} + parts);
}

void Prompts::openSettings(const QString &page)
{
    if (!m_demo) {
        QProcess::startDetached(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), page});
    }
    dismiss();
}

void Prompts::stickyKeysShortcut()
{
    if (keyboardAccess().readEntry("StickyKeys", false)) {
        setStickyKeys(false);
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                      QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        message << tr("Accessibility") << uint(0) << QStringLiteral("preferences-desktop-accessibility") << tr("Sticky keys are off")
                << tr("Press Shift five times to turn them on again.") << QStringList() << QVariantMap() << int(5000);
        QDBusConnection::sessionBus().asyncCall(message);
        return;
    }
    // Another prompt on screen matters more; pressing Shift five times
    // again asks once it has gone.
    if (!m_showing.isEmpty()) {
        return;
    }
    m_info.clear();
    show(QStringLiteral("stickykeys"));
}

void Prompts::turnOnStickyKeys()
{
    if (!m_demo) {
        setStickyKeys(true);
    }
    dismiss();
}

void Prompts::openKeyboardSettings()
{
    if (!m_demo) {
        QProcess::startDetached(QStringLiteral("wildos-settings"), {QStringLiteral("--page"), QStringLiteral("accessibility")});
    }
    dismiss();
}

void Prompts::readBattery()
{
    auto message = QDBusMessage::createMethodCall(upower, displayDevice, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    message << upowerDevice;
    message.setAutoStartService(false);
    QDBusReply<QVariantMap> reply = QDBusConnection::systemBus().call(message, QDBus::Block, 2000);
    if (!reply.isValid()) {
        return;
    }
    upowerChanged(upowerDevice, reply.value(), {});
}

void Prompts::upowerChanged(const QString &interface, const QVariantMap &changed, const QStringList &)
{
    if (interface != upowerDevice) {
        return;
    }
    if (changed.contains(QStringLiteral("Percentage"))) {
        m_percent = changed.value(QStringLiteral("Percentage")).toDouble();
    }
    if (changed.contains(QStringLiteral("State"))) {
        m_state = changed.value(QStringLiteral("State")).toUInt();
    }
    if (changed.contains(QStringLiteral("TimeToEmpty"))) {
        m_timeToEmpty = changed.value(QStringLiteral("TimeToEmpty")).toLongLong();
    }
    if (changed.contains(QStringLiteral("Type")) || changed.contains(QStringLiteral("IsPresent"))) {
        // Type 2 is a battery; a desktop's display device is a line power.
        m_isBattery = changed.value(QStringLiteral("Type"), 2).toUInt() == 2 && changed.value(QStringLiteral("IsPresent"), true).toBool();
    }
    onBatteryChanged();
}

void Prompts::onBatteryChanged()
{
    const KConfigGroup levels = KSharedConfig::openConfig(QStringLiteral("powerdevilrc"))->group(QStringLiteral("BatteryManagement"));
    const int saverLevel = levels.readEntry("BatteryLowLevel", 10);
    const int criticalLevel = levels.readEntry("BatteryCriticalLevel", 5);
    if (!m_isBattery || !discharging(m_state)) {
        // Plugged in: the next discharge warns at each level again.
        m_batteryTier = 0;
        if (m_showing == QLatin1String("battery")) {
            m_showing.clear();
            Q_EMIT showingChanged();
        }
        return;
    }
    // A level the person moved battery saver or the critical warning
    // over is not warned about twice.
    int tier = 0;
    if (m_percent <= reserveLevel && reserveLevel > criticalLevel) {
        tier = 3;
    } else if (m_percent <= lowLevel && lowLevel > criticalLevel && lowLevel < saverLevel) {
        tier = 2;
    } else if (m_percent <= saverLevel) {
        tier = 1;
    }
    if (tier == 0) {
        return;
    }
    m_info.insert(QStringLiteral("percent"), qRound(m_percent));
    m_info.insert(QStringLiteral("minutes"), m_timeToEmpty > 0 ? int(m_timeToEmpty / 60) : 0);
    // At the critical level powerdevil's own warning, with its countdown,
    // is the one that speaks.
    if (tier <= m_batteryTier || m_percent <= criticalLevel) {
        if (m_showing == QLatin1String("battery")) {
            Q_EMIT infoChanged();
        }
        return;
    }
    m_batteryTier = tier;
    m_info.insert(QStringLiteral("reserve"), tier == 3);
    const QStringList choices = profileCall(QStringLiteral("profileChoices")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    const QString current = profileCall(QStringLiteral("currentProfile"));
    m_info.insert(QStringLiteral("saver"), choices.contains(QLatin1String("power-saver")));
    m_info.insert(QStringLiteral("saverOn"), current == QLatin1String("power-saver"));
    playSound(tier == 3 ? QStringLiteral("battery-caution") : QStringLiteral("battery-low"));
    show(QStringLiteral("battery"));
}

void Prompts::batterySaver()
{
    if (!m_demo) {
        profileCall(QStringLiteral("setProfile"), {QStringLiteral("power-saver")});
    }
    m_showing.clear();
    Q_EMIT showingChanged();
}

bool Prompts::restartPending() const
{
    return QFileInfo::exists(rebootRequired) || QFileInfo::exists(preparedUpdate);
}

QDateTime Prompts::scheduled() const
{
    return QDateTime::fromString(restartConfig().readEntry("At", QString()), Qt::ISODate);
}

void Prompts::setScheduled(const QDateTime &when)
{
    KConfigGroup group = restartConfig();
    if (when.isValid()) {
        group.writeEntry("At", when.toString(Qt::ISODate), KConfig::Notify);
        group.writeEntry("Label", describe(when, QDateTime::currentDateTime()), KConfig::Notify);
        group.writeEntry("SetAt", QDateTime::currentDateTime().toString(Qt::ISODate), KConfig::Notify);
    } else {
        group.deleteEntry("At", KConfig::Notify);
        group.deleteEntry("Label", KConfig::Notify);
        group.deleteEntry("SetAt", KConfig::Notify);
    }
    group.sync();
}

void Prompts::checkRestart()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime at = scheduled();
    // Settings may ask for a restart PackageKit reported without leaving
    // a file behind, so a time the person picked counts as pending too.
    if (!restartPending() && !at.isValid()) {
        m_restartAsked = false;
        return;
    }
    if (at.isValid()) {
        if (now < at || m_countdown > 0) {
            return;
        }
        if (at.secsTo(now) > lateMinutes * 60) {
            setScheduled({});
            showRestart();
            return;
        }
        // The time the person picked: a minute's warning, then restart.
        m_info.insert(QStringLiteral("mode"), QStringLiteral("countdown"));
        m_countdown = warningSeconds;
        m_countdownTimer.start();
        Q_EMIT countdownChanged();
        show(QStringLiteral("restart"));
        return;
    }
    if (m_showing.isEmpty() && (!m_snoozedUntil.isValid() || now >= m_snoozedUntil) && !quietForUpdates(now)) {
        showRestart();
    }
}

void Prompts::buildTimes()
{
    const QDateTime now = QDateTime::currentDateTime();
    QList<QDateTime> times;
    const QDate today = now.date();
    if (now.time() < QTime(22, 30)) {
        times << QDateTime(today, QTime(23, 0));
    }
    times << QDateTime(now.time() < QTime(2, 30) ? today : today.addDays(1), QTime(3, 0));
    times << QDateTime(today.addDays(1), QTime(12, 0));
    times << QDateTime(today.addDays(1), QTime(18, 0));
    m_times.clear();
    for (const QDateTime &when : std::as_const(times)) {
        m_times.append(QVariantMap{{QStringLiteral("text"), describe(when, now)}, {QStringLiteral("value"), when.toString(Qt::ISODate)}});
    }
}

void Prompts::showRestart()
{
    buildTimes();
    bool security = false;
    QFile pkgs(rebootRequired + QStringLiteral(".pkgs"));
    if (!m_demo && pkgs.open(QIODevice::ReadOnly)) {
        const QStringList names = QString::fromUtf8(pkgs.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (!names.isEmpty()) {
            QProcess apt;
            apt.start(QStringLiteral("apt-cache"), QStringList{QStringLiteral("policy")} + names);
            if (apt.waitForFinished(3000)) {
                security = QString::fromUtf8(apt.readAllStandardOutput()).contains(QLatin1String("-security"));
            }
        }
    }
    if (m_demo) {
        security = true;
    }
    // What the Wild OS update waiting on this restart brings, in a few
    // words, left by Settings > Updates when it installed it.
    QString summary;
    QFile summaryFile(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/wildos-update-summary"));
    if (!m_demo && summaryFile.open(QIODevice::ReadOnly)) {
        summary = QString::fromUtf8(summaryFile.readAll()).trimmed();
    } else if (m_demo) {
        summary = QStringLiteral("3 fixes and 2 improvements");
    }
    const QDateTime at = scheduled();
    m_info.insert(QStringLiteral("security"), security);
    m_info.insert(QStringLiteral("summary"), summary);
    m_info.insert(QStringLiteral("mode"), QStringLiteral("ask"));
    m_info.insert(QStringLiteral("scheduled"), at.isValid() ? describe(at, QDateTime::currentDateTime()) : QString());
    m_restartAsked = true;
    show(QStringLiteral("restart"));
}

void Prompts::restartNow()
{
    m_countdownTimer.stop();
    m_countdown = 0;
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_demo) {
        return;
    }
    setScheduled({});
    // An update PackageKit prepared to install while the computer starts
    // needs telling to go ahead.
    if (QFileInfo::exists(preparedUpdate) && !QFileInfo::exists(QStringLiteral("/system-update"))) {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PackageKit"), QStringLiteral("/org/freedesktop/PackageKit"),
                                                      QStringLiteral("org.freedesktop.PackageKit.Offline"), QStringLiteral("Trigger"));
        message << QStringLiteral("reboot");
        QDBusConnection::systemBus().call(message, QDBus::Block, 10000);
    }
    rebootGracefully();
    if (m_oneShot) {
        QTimer::singleShot(500, qApp, &QCoreApplication::quit);
    }
}

void Prompts::schedule(const QString &when)
{
    const QDateTime at = QDateTime::fromString(when, Qt::ISODate);
    if (!at.isValid()) {
        return;
    }
    if (!m_demo) {
        setScheduled(at);
    }
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_oneShot) {
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    }
}

void Prompts::notNow()
{
    if (m_countdown > 0) {
        // Stopping the warning also drops the time; the prompt comes back
        // later to pick another.
        m_countdownTimer.stop();
        m_countdown = 0;
        Q_EMIT countdownChanged();
        setScheduled({});
    }
    m_snoozedUntil = QDateTime::currentDateTime().addSecs(snoozeHours * 3600);
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_oneShot) {
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    }
}

void Prompts::notResponding(qint64 pid, const QString &appId, const QString &caption, const QString &handle, bool local)
{
    m_oneShot = true;
    m_pid = pid;
    // Without a desktop file the window title is the best name there is.
    QString name = caption.isEmpty() ? appId : caption;
    QString icon;
    if (const KService::Ptr service = KService::serviceByDesktopName(appId)) {
        name = service->name();
        icon = service->icon();
    }
    m_info = {
        {QStringLiteral("appName"), name},
        {QStringLiteral("iconName"), icon},
        {QStringLiteral("caption"), caption},
        {QStringLiteral("handle"), handle},
        {QStringLiteral("local"), local},
    };
    show(QStringLiteral("notresponding"));
}

// The app's windows are frozen, so asking it to close would go unanswered.
void Prompts::endTask()
{
    if (!m_demo && m_pid > 0 && m_info.value(QStringLiteral("local")).toBool()) {
        ::kill(pid_t(m_pid), SIGKILL);
    }
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_oneShot) {
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    }
}

void Prompts::windowsMode(const QString &id, const QString &name, const QString &icon, const QString &target)
{
    m_oneShot = true;
    m_windowsId = id;
    m_windowsTarget = target;
    m_info = {
        {QStringLiteral("appName"), name.isEmpty() ? tr("This app") : name},
        {QStringLiteral("iconName"), icon},
    };
    show(QStringLiteral("windowsmode"));
}

void Prompts::useWindowsMode()
{
    if (!m_demo) {
        // The switch Settings > Windows apps shows as "Windows app support".
        KConfigGroup group = KSharedConfig::openConfig(QStringLiteral("wildos-appbridgerc"))->group(QStringLiteral("General"));
        group.writeEntry("Enabled", true, KConfig::Notify);
        group.sync();
        if (!m_windowsId.isEmpty()) {
            QStringList args{QStringLiteral("--run"), m_windowsId};
            if (!m_windowsTarget.isEmpty()) {
                args << QStringLiteral("--target") << m_windowsTarget;
            }
            QProcess::startDetached(QStringLiteral("wildos-appbridge"), args);
        }
    }
    m_showing.clear();
    Q_EMIT showingChanged();
    if (m_oneShot) {
        QTimer::singleShot(150, qApp, &QCoreApplication::quit);
    }
}

void Prompts::askWindowsShutdown(const QString &action, const QString &appsJson, const QDBusMessage &reply)
{
    // A second ask while one is showing (two sign-outs at once) settles the
    // first the safe way.
    if (m_shutdownReply.type() == QDBusMessage::MethodCallMessage) {
        QDBusConnection::sessionBus().send(m_shutdownReply.createReply(safeShutdownAnswer()));
    }
    m_shutdownReply = reply;
    m_shutdownAction = action;
    QVariantList apps;
    QStringList unsavedDocs;
    QString unsavedApp;
    bool oneApp = true;
    for (const QJsonValue &v : QJsonDocument::fromJson(appsJson.toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        const QString app = o.value(QStringLiteral("app")).toString().left(80);
        QString document = o.value(QStringLiteral("document")).toString().left(120);
        const QJsonValue unsaved = o.value(QStringLiteral("unsaved"));
        QString id = app.toLower();
        id.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
        apps << QVariantMap{
            {QStringLiteral("app"), app},
            {QStringLiteral("document"), document.isEmpty() ? app : document},
            {QStringLiteral("state"), unsaved.isBool() ? (unsaved.toBool() ? QStringLiteral("unsaved") : QStringLiteral("saved")) : QStringLiteral("open")},
            {QStringLiteral("icon"), QStringLiteral("wildos-winmode-") + id},
        };
        if (unsaved.toBool()) {
            // "Budget 2027.xlsx" reads as "Budget 2027" in a sentence.
            const QString stem = document.section(QLatin1Char('.'), 0, -2);
            unsavedDocs << (stem.isEmpty() ? document : stem);
            oneApp = oneApp && (unsavedApp.isEmpty() || unsavedApp == app);
            unsavedApp = app;
        }
    }
    QString reopen;
    if (!unsavedDocs.isEmpty() && oneApp) {
        const QString list = unsavedDocs.size() == 1
            ? unsavedDocs.first()
            : tr("%1 and %2").arg(unsavedDocs.mid(0, unsavedDocs.size() - 1).join(tr(", ")), unsavedDocs.last());
        reopen = tr("%1 opens with %2 just as you left them.").arg(unsavedApp, list);
    }
    // Empty: the card says "your Windows apps open just as you left them"
    // in its own sentence.
    m_info = {
        {QStringLiteral("action"), action},
        {QStringLiteral("apps"), apps},
        {QStringLiteral("reopen"), reopen},
    };
    // Wild OS shutting down can't wait for ever, so after a minute the work
    // is kept. Restarting or shutting down Windows alone can wait: nothing
    // happens until the person says.
    const bool windowsOnly = action.startsWith(QLatin1String("windows-"));
    m_countdown = windowsOnly ? 0 : 60;
    Q_EMIT countdownChanged();
    m_shutdownTimer.stop();
    if (!windowsOnly) {
        m_shutdownTimer.start();
    }
    show(QStringLiteral("windowsshutdown"));
}

QString Prompts::safeShutdownAnswer() const
{
    // Wild OS ending the session keeps the work; Windows' own restart or
    // shutdown simply doesn't happen.
    return m_shutdownAction.startsWith(QLatin1String("windows-")) ? QStringLiteral("back") : QStringLiteral("keep");
}

void Prompts::answerWindowsShutdown(const QString &choice)
{
    m_shutdownTimer.stop();
    m_countdown = 0;
    Q_EMIT countdownChanged();
    if (m_shutdownReply.type() == QDBusMessage::MethodCallMessage) {
        QDBusConnection::sessionBus().send(m_shutdownReply.createReply(choice));
    }
    m_shutdownReply = QDBusMessage();
    m_showing.clear();
    Q_EMIT showingChanged();
}

void Prompts::askWindowsDevices(const QString &appName, const QString &devicesJson, const QDBusMessage &reply)
{
    if (m_devicesReply.type() == QDBusMessage::MethodCallMessage) {
        QDBusConnection::sessionBus().send(m_devicesReply.createReply(QStringLiteral("{\"choice\":\"deny\"}")));
    }
    m_devicesReply = reply;
    const QJsonObject devices = QJsonDocument::fromJson(devicesJson.toUtf8()).object();
    QVariantList cameras;
    for (const QJsonValue &v : devices.value(QStringLiteral("cameras")).toArray()) {
        cameras << QVariantMap{{QStringLiteral("value"), v.toString()}, {QStringLiteral("text"), v.toString()}};
    }
    QVariantList microphones;
    for (const QJsonValue &v : devices.value(QStringLiteral("microphones")).toArray()) {
        const QJsonObject m = v.toObject();
        microphones << QVariantMap{{QStringLiteral("value"), m.value(QStringLiteral("id")).toString()}, {QStringLiteral("text"), m.value(QStringLiteral("name")).toString()}};
    }
    m_info = {
        {QStringLiteral("appName"), appName.left(80)},
        {QStringLiteral("cameras"), cameras},
        {QStringLiteral("microphones"), microphones},
    };
    show(QStringLiteral("windowsdevices"));
}

void Prompts::answerWindowsDevices(bool allow, const QString &camera, const QString &microphone)
{
    QJsonObject answer{{QStringLiteral("choice"), allow ? QStringLiteral("allow") : QStringLiteral("deny")}};
    if (allow) {
        QJsonObject chosen;
        if (!camera.isEmpty()) {
            chosen.insert(QStringLiteral("camera"), camera);
        }
        if (!microphone.isEmpty()) {
            chosen.insert(QStringLiteral("microphone"), microphone);
        }
        answer.insert(QStringLiteral("devices"), chosen);
    }
    if (m_devicesReply.type() == QDBusMessage::MethodCallMessage) {
        QDBusConnection::sessionBus().send(m_devicesReply.createReply(QString::fromUtf8(QJsonDocument(answer).toJson(QJsonDocument::Compact))));
    }
    m_devicesReply = QDBusMessage();
    m_showing.clear();
    Q_EMIT showingChanged();
}

void Prompts::windowsStarting(const QString &appName, const QString &iconName, int seconds, bool cold)
{
    // A question already on screen matters more than a progress card.
    if (!m_showing.isEmpty() && m_showing != QLatin1String("windowsstarting")) {
        return;
    }
    m_info = {
        {QStringLiteral("appName"), appName.left(80)},
        {QStringLiteral("iconName"), iconName},
        {QStringLiteral("seconds"), qBound(1, seconds, 600)},
        {QStringLiteral("cold"), cold},
    };
    show(QStringLiteral("windowsstarting"));
}

void Prompts::windowsStartingDone()
{
    if (m_showing == QLatin1String("windowsstarting")) {
        dismiss();
    }
}

void Prompts::showAutoPlay(const QVariantMap &info)
{
    // A prompt already up matters more; the toast stays in the
    // notification list to be chosen from later.
    if (!m_showing.isEmpty() && m_showing != QLatin1String("autoplay")) {
        return;
    }
    m_info = info;
    show(QStringLiteral("autoplay"));
}

void Prompts::chooseAutoPlay(const QString &choice, bool always)
{
    const int token = m_info.value(QStringLiteral("token")).toInt();
    m_showing.clear();
    Q_EMIT showingChanged();
    if (!m_demo && token > 0) {
        Q_EMIT autoPlayChosen(token, choice, always);
    }
}

void Prompts::cancelAutoPlay(int token)
{
    if (m_showing == QLatin1String("autoplay") && m_info.value(QStringLiteral("token")).toInt() == token) {
        m_showing.clear();
        Q_EMIT showingChanged();
    }
}

void Prompts::demo(const QString &kind)
{
    m_demo = true;
    if (kind == QLatin1String("battery")) {
        m_info = {{QStringLiteral("percent"), 10}, {QStringLiteral("minutes"), 25}, {QStringLiteral("saver"), true}, {QStringLiteral("saverOn"), false}};
        show(kind);
    } else if (kind == QLatin1String("batteryreserve")) {
        m_info = {{QStringLiteral("percent"), 7}, {QStringLiteral("minutes"), 9}, {QStringLiteral("saver"), true}, {QStringLiteral("saverOn"), true},
                  {QStringLiteral("reserve"), true}};
        show(QStringLiteral("battery"));
    } else if (kind == QLatin1String("restart")) {
        showRestart();
    } else if (kind == QLatin1String("countdown")) {
        m_info = {{QStringLiteral("mode"), QStringLiteral("countdown")}, {QStringLiteral("security"), true}};
        m_countdown = 48;
        show(QStringLiteral("restart"));
    } else if (kind == QLatin1String("notresponding")) {
        m_info = {{QStringLiteral("appName"), QStringLiteral("Invoice Maker")}, {QStringLiteral("local"), true}};
        show(kind);
    } else if (kind == QLatin1String("windowsmode")) {
        m_info = {{QStringLiteral("appName"), QStringLiteral("Invoice Maker")}};
        show(kind);
    } else if (kind == QLatin1String("windowsshutdown")) {
        askWindowsShutdown(QStringLiteral("shutdown"),
                           QStringLiteral("[{\"app\":\"Excel\",\"document\":\"Budget 2027.xlsx\",\"unsaved\":true},"
                                          "{\"app\":\"Excel\",\"document\":\"Book1\",\"unsaved\":true},"
                                          "{\"app\":\"Word\",\"document\":\"Quote for Harbour Café.docx\",\"unsaved\":false}]"),
                           QDBusMessage());
    } else if (kind == QLatin1String("windowsrestart") || kind == QLatin1String("windowspoweroff")) {
        // The taskbar panel's Restart and Shut down for Windows alone.
        askWindowsShutdown(kind == QLatin1String("windowsrestart") ? QStringLiteral("windows-restart") : QStringLiteral("windows-shutdown"),
                           QStringLiteral("[{\"app\":\"Excel\",\"document\":\"Budget 2027.xlsx\",\"unsaved\":true},"
                                          "{\"app\":\"Invoice Maker\",\"document\":\"March invoices\",\"unsaved\":null},"
                                          "{\"app\":\"Notepad\",\"document\":\"notes.txt\",\"unsaved\":false}]"),
                           QDBusMessage());
    } else if (kind == QLatin1String("windowsdevices")) {
        askWindowsDevices(QStringLiteral("Zoom"),
                          QStringLiteral("{\"cameras\":[\"Integrated webcam\"],\"microphones\":[{\"id\":\"alsa_input.pci\",\"name\":\"Laptop microphone\"}]}"),
                          QDBusMessage());
    } else if (kind == QLatin1String("windowsstarting")) {
        windowsStarting(QStringLiteral("Word"), QString(), 60, true);
    } else if (kind.startsWith(QLatin1String("compat32"))) {
        // compat32, compat32-locked or compat32-pending
        const QString mode = kind.section(QLatin1Char('-'), 1);
        m_info = {{QStringLiteral("appName"), QStringLiteral("Steam")}, {QStringLiteral("iconName"), QStringLiteral("steam")},
                  {QStringLiteral("mode"), mode.isEmpty() ? QStringLiteral("off") : mode}};
        show(QStringLiteral("compat32"));
    } else if (kind.startsWith(QLatin1String("gameready"))) {
        // gameready, gameready-locked, gameready-pending or gameready-done
        const QString mode = kind.section(QLatin1Char('-'), 1);
        m_info = {{QStringLiteral("launcherName"), QStringLiteral("Steam")}, {QStringLiteral("iconName"), QStringLiteral("steam")},
                  {QStringLiteral("compat"), mode == QLatin1String("locked") || mode == QLatin1String("pending") ? mode : QStringLiteral("off")},
                  {QStringLiteral("antiCheat"), QStringLiteral("off")}, {QStringLiteral("antiCheatRestart"), true},
                  {QStringLiteral("stage"), mode == QLatin1String("done") ? QStringLiteral("done") : QStringLiteral("ask")},
                  {QStringLiteral("turnedOn32bit"), true}, {QStringLiteral("turnedOnAntiCheat"), true}, {QStringLiteral("restartDue"), true}};
        show(QStringLiteral("gameready"));
    } else if (kind.startsWith(QLatin1String("autoplay"))) {
        // autoplay, autoplay-card or autoplay-phone
        const QString type = kind.section(QLatin1Char('-'), 1);
        m_info = {{QStringLiteral("name"), type == QLatin1String("phone") ? QStringLiteral("Pixel 8") : QStringLiteral("KINGSTON")},
                  {QStringLiteral("kind"), type.isEmpty() ? QStringLiteral("removable") : type},
                  {QStringLiteral("canImport"), true}};
        show(QStringLiteral("autoplay"));
    } else if (kind == QLatin1String("stickykeys")) {
        m_info.clear();
        show(kind);
    }
}
