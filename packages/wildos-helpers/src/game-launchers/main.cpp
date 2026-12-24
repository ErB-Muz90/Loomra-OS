// Notices a game launcher (Steam, Heroic, Lutris) being installed and asks
// the session's system dialogs (wildos-system-dialogs, ShowGameReady) to
// offer what games need that Loomra OS keeps off: Steam and 32-bit apps, and
// anti-cheat support.
//
// It is not left running: wildos-game-launchers.path starts it each time
// the folders apps are listed from change, and the service starts it once
// at sign-in, for a launcher another account installed for everyone. It
// looks, asks if there is something new, and ends.
//
// Each launcher is offered once per account. The ones already offered are
// listed in $XDG_STATE_HOME/wildos/game-launchers. The first run, with no
// list yet, only writes down what is already installed: people who had
// Steam before this card existed set it up their own way, and a card out of
// the blue the first time any app is installed would only puzzle them.
//
// The dialogs decide whether the card is needed (both may already be on)
// and answer shown, ready (nothing to turn on), busy (another prompt is on
// screen) or unavailable (Settings is too old to do it). A launcher is
// written down only after shown or ready, so a busy screen or a session
// still starting means it is offered later instead of never.
//
//   --print   say which launcher would be offered instead of asking, and
//             write nothing down (for checking the detection)
//
// WILDOS_GAME_LAUNCHER_DIRS (folders separated by colons) replaces the
// folders looked in, for the same purpose.

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QThread>

#include <cstdio>

namespace {

struct Launcher {
    const char *id;
    // Flathub's id first: it is what the Store installs.
    QList<const char *> desktopIds;
};

// In the order the card names them when several arrive at once. Steam is
// first because it is the one that needs 32-bit apps for itself. Bottles
// and ProtonPlus are left out: Bottles is for Windows apps in general, and
// ProtonPlus only fetches Proton versions for the launchers here.
const QList<Launcher> launchers = {
    {"steam", {"com.valvesoftware.Steam", "steam"}},
    {"heroic", {"com.heroicgameslauncher.hgl", "heroic"}},
    {"lutris", {"net.lutris.Lutris", "lutris"}},
};

const QString service = QStringLiteral("org.wildos.SystemDialogs");
const QString path = QStringLiteral("/Dialogs");

QStringList folders()
{
    const QString chosen = qEnvironmentVariable("WILDOS_GAME_LAUNCHER_DIRS");
    if (!chosen.isEmpty())
        return chosen.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    return {
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/usr/share/applications"),
    };
}

QString stateFile()
{
    QString base = qEnvironmentVariable("XDG_STATE_HOME");
    if (base.isEmpty() || !QDir::isAbsolutePath(base))
        base = QDir::homePath() + QStringLiteral("/.local/state");
    return base + QStringLiteral("/wildos/game-launchers");
}

// The launcher and the desktop file it was found by, for each one
// installed.
QList<std::pair<QString, QString>> installed()
{
    const QStringList dirs = folders();
    QList<std::pair<QString, QString>> found;
    for (const Launcher &launcher : launchers) {
        for (const char *desktopId : launcher.desktopIds) {
            const QString name = QString::fromLatin1(desktopId) + QStringLiteral(".desktop");
            bool there = false;
            for (const QString &dir : dirs) {
                // A Flatpak's export is a link into the app's files; a
                // dangling one is an app halfway through being removed.
                if (QFileInfo(dir + QLatin1Char('/') + name).exists()) {
                    there = true;
                    break;
                }
            }
            if (there) {
                found.append({QString::fromLatin1(launcher.id), QString::fromLatin1(desktopId)});
                break;
            }
        }
    }
    return found;
}

bool readSeen(QSet<QString> *seen)
{
    QFile file(stateFile());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    for (const QByteArray &line : file.readAll().split('\n')) {
        const QString id = QString::fromUtf8(line.trimmed());
        if (!id.isEmpty())
            seen->insert(id);
    }
    return true;
}

bool writeSeen(const QSet<QString> &seen)
{
    const QString name = stateFile();
    QDir().mkpath(QFileInfo(name).path());
    QStringList ids(seen.cbegin(), seen.cend());
    ids.sort();
    QSaveFile file(name);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(ids.join(QLatin1Char('\n')).toUtf8() + '\n');
    return file.commit();
}

// The dialogs' answer, or an empty string when they could not be asked.
QString ask(const QString &launcher, const QString &desktopId)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(service))
        return {};
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, service, QStringLiteral("ShowGameReady"));
    message << launcher << desktopId;
    const QDBusMessage reply = bus.call(message, QDBus::Block, 10000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return reply.arguments().constFirst().toString();
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    const bool print = args == QStringList{QStringLiteral("--print")};
    if (!args.isEmpty() && !print) {
        std::fputs("usage: wildos-game-launchers [--print]\n", stderr);
        return 2;
    }

    const auto found = installed();
    QSet<QString> seen;
    if (!readSeen(&seen)) {
        for (const auto &[id, desktopId] : found)
            seen.insert(id);
        if (print) {
            std::puts("first run: nothing offered");
            return 0;
        }
        return writeSeen(seen) ? 0 : 1;
    }

    QList<std::pair<QString, QString>> fresh;
    for (const auto &item : found) {
        if (!seen.contains(item.first))
            fresh.append(item);
    }
    if (fresh.isEmpty())
        return 0;
    if (print) {
        std::printf("offer %s (%s)\n", qPrintable(fresh.constFirst().first), qPrintable(fresh.constFirst().second));
        return 0;
    }

    // At sign-in the dialogs may still be starting, and another prompt on
    // screen comes first; wait a while for both rather than lose the card.
    QString answer;
    for (int attempt = 0; attempt < 40; ++attempt) {
        answer = ask(fresh.constFirst().first, fresh.constFirst().second);
        if (answer == QLatin1String("shown") || answer == QLatin1String("ready") || answer == QLatin1String("unavailable"))
            break;
        if (answer.isEmpty() && attempt >= 6)
            break;
        QThread::sleep(answer.isEmpty() ? 5 : 15);
    }
    if (answer != QLatin1String("shown") && answer != QLatin1String("ready"))
        return 0;
    for (const auto &item : fresh)
        seen.insert(item.first);
    return writeSeen(seen) ? 0 : 1;
}
