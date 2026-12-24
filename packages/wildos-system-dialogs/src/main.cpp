#include "agent.h"
#include "devices.h"
#include "installs.h"
#include "prompts.h"
#include "security.h"
#include "session.h"
#include "verifier.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QPointer>
#include <QTimer>
#include <QQuickStyle>
#include <QTextStream>
#include <QUrl>

#include <functional>
#include <malloc.h>
#include <memory>

namespace
{
// A prompt window made when it is needed and dropped a minute after the
// last one closed, instead of being kept for the whole session: once shown,
// its interface held about 30 MB. A closed one is never shown again: the
// next request gets a new one, which picks up the request already waiting.
class OnDemand : public QObject
{
public:
    OnDemand(QQmlEngine *engine, const char *type, std::function<bool()> needed, QObject *parent)
        : QObject(parent)
        , m_engine(engine)
        , m_type(type)
        , m_needed(std::move(needed))
    {
        m_drop.setSingleShot(true);
        m_drop.setInterval(60 * 1000);
        connect(&m_drop, &QTimer::timeout, this, [this] {
            if (m_object && !m_needed()) {
                delete m_object.data();
                // The allocator keeps freed memory for reuse; hand it back.
                QTimer::singleShot(0, [] { malloc_trim(0); });
            }
        });
    }

    void update()
    {
        if (!m_needed()) {
            if (m_object) {
                m_drop.start();
            }
            return;
        }
        if (m_object) {
            if (!m_drop.isActive()) {
                return;
            }
            // It closed and was waiting to be dropped: a fresh one is made
            // instead of showing the hidden one again. Shown again within
            // the minute, its window drew nothing on NVIDIA under Wayland
            // (eglSwapBuffers failed with EGL_BAD_SURFACE, as Surface::hide
            // gives its graphics back), so the password prompt never
            // appeared and the request was cancelled unseen.
            m_drop.stop();
            delete m_object.data();
        }
        m_drop.stop();
        QQmlComponent component(m_engine);
        component.loadFromModule("WildOS.SystemDialogs", QString::fromLatin1(m_type));
        m_object = component.create();
        if (!m_object) {
            qWarning("wildos-dialogs: %s did not load: %s", m_type, qPrintable(component.errorString()));
        }
    }

private:
    QQmlEngine *m_engine;
    const char *m_type;
    std::function<bool()> m_needed;
    QPointer<QObject> m_object;
    QTimer m_drop;
};
}

// One program for every Loomra OS system dialog:
//
//   wildos-dialogs --session        the session service (systemd user unit):
//                                   permission prompts, Ctrl+Alt+Del kept
//                                   loaded so it opens at once, battery and
//                                   restart prompts, the sticky keys
//                                   shortcut's prompt, device toasts and
//                                   AutoPlay
//   wildos-dialogs security         Ctrl+Alt+Del (KWin's shortcut)
//   wildos-dialogs restart          the restart prompt (Settings > Updates)
//   wildos-dialogs windows-mode     from the App Bridge
//   kwin_killer_helper ...          KWin's "not responding" helper, which
//                                   this replaces (a diverted symlink)
//   wildos-dialogs --preview board  a board drawn over a picture, for
//                                   design reviews
int main(int argc, char *argv[])
{
    const bool killer = QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == QLatin1String("kwin_killer_helper");

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("wildos-dialogs"));
    app.setOrganizationDomain(QStringLiteral("wildos.io"));
    app.setApplicationDisplayName(QStringLiteral("Loomra OS"));
    app.setApplicationVersion(QStringLiteral(WILDOS_DIALOGS_VERSION));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Loomra OS system dialogs"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("mode"), QStringLiteral("security, restart, windows-mode or not-responding"));
    const QCommandLineOption sessionOption(QStringLiteral("session"), QStringLiteral("Run the session service."));
    const QCommandLineOption previewOption(QStringLiteral("preview"), QStringLiteral("Draw a board for a design review."), QStringLiteral("board"));
    const QCommandLineOption backdropOption(QStringLiteral("backdrop"), QStringLiteral("The picture behind a preview."), QStringLiteral("image"));
    const QCommandLineOption grabOption(QStringLiteral("grab"), QStringLiteral("Save a preview as a picture and quit."), QStringLiteral("png"));
    const QCommandLineOption demoOption(QStringLiteral("demo"), QStringLiteral("Show a prompt with made-up values on the real desktop."), QStringLiteral("kind"));
    // KWin's kill helper arguments.
    const QCommandLineOption pidOption(QStringLiteral("pid"), QStringLiteral("Process of the app."), QStringLiteral("pid"));
    const QCommandLineOption hostOption(QStringLiteral("hostname"), QStringLiteral("Computer the app runs on."), QStringLiteral("host"));
    const QCommandLineOption captionOption(QStringLiteral("windowname"), QStringLiteral("Title of its window."), QStringLiteral("caption"));
    const QCommandLineOption appOption(QStringLiteral("applicationname"), QStringLiteral("Its desktop file name."), QStringLiteral("name"));
    const QCommandLineOption widOption(QStringLiteral("wid"), QStringLiteral("Its window."), QStringLiteral("id"));
    const QCommandLineOption timestampOption(QStringLiteral("timestamp"), QStringLiteral("Time of the click."), QStringLiteral("time"));
    // Windows mode.
    const QCommandLineOption idOption(QStringLiteral("id"), QStringLiteral("Windows app id."), QStringLiteral("id"));
    const QCommandLineOption nameOption(QStringLiteral("name"), QStringLiteral("Windows app name."), QStringLiteral("name"));
    const QCommandLineOption iconOption(QStringLiteral("icon"), QStringLiteral("Windows app icon."), QStringLiteral("icon"));
    const QCommandLineOption targetOption(QStringLiteral("target"), QStringLiteral("Program to start."), QStringLiteral("path"));
    parser.addOptions({sessionOption, previewOption, backdropOption, grabOption, demoOption, pidOption, hostOption, captionOption, appOption, widOption,
                       timestampOption, idOption, nameOption, iconOption, targetOption});
    parser.process(app);

    const QString mode = killer ? QStringLiteral("not-responding") : parser.positionalArguments().value(0);
    const bool session = parser.isSet(sessionOption);
    const QString preview = parser.value(previewOption);

    // "wildos-dialogs explain <action id> [--target program] [--pid asker]"
    // prints what the permission prompt would say, for checking a request
    // without raising one.
    if (mode == QLatin1String("explain")) {
        QHash<QString, QString> details;
        if (parser.isSet(targetOption)) {
            details.insert(QStringLiteral("program"), parser.value(targetOption));
        }
        if (parser.isSet(pidOption)) {
            details.insert(QStringLiteral("polkit.subject-pid"), parser.value(pidOption));
        }
        const QString action = parser.positionalArguments().value(1);
        const Verdict verdict = Verifier::check(action, QStringLiteral("Authentication is required to do this"), details);
        QTextStream out(stdout);
        out << "App: " << verdict.appName << " (" << verdict.iconName << ")\n"
            << "Says: " << verdict.purpose << '\n'
            << (verdict.verified ? QStringLiteral("Verified") : QStringLiteral("Not verified: ") + verdict.why) << '\n'
            << "Program: " << verdict.program << "\nAsked by: " << verdict.caller << "\nPackage: " << verdict.package << " from " << verdict.origin
            << "\nPublisher: " << verdict.vendor << Qt::endl;
        return 0;
    }

    if (mode == QLatin1String("security") && !parser.isSet(demoOption) && DialogsService::forward(QStringLiteral("ShowSecurity"))) {
        return 0;
    }
    if (mode == QLatin1String("restart") && !parser.isSet(demoOption) && DialogsService::forward(QStringLiteral("ShowRestart"))) {
        return 0;
    }
    if (!session && preview.isEmpty() && !QStringList{QStringLiteral("security"), QStringLiteral("restart"), QStringLiteral("windows-mode"),
                                                        QStringLiteral("not-responding"), QStringLiteral("permission")}
                                               .contains(mode)) {
        parser.showHelp(1);
    }

    if (killer) {
        // KWin hands over an activation token for this desktop file.
        app.setDesktopFileName(QStringLiteral("org.kde.kwin.killer"));
    } else {
        app.setDesktopFileName(QStringLiteral("org.wildos.security"));
    }
    if (!preview.isEmpty()) {
        qputenv("WILDOS_DIALOGS_PREVIEW", "1");
    }

    // Left to the end of the process on purpose: polkit-qt crashes when a
    // listener is torn down during QCoreApplication destruction.
    auto *agent = new Agent;
    auto *security = new Security(&app);
    auto *prompts = new Prompts(&app);
    auto *installs = new Installs(&app);
    qmlRegisterSingletonInstance("WildOS.SystemDialogs.Backend", 1, 0, "Agent", agent);
    qmlRegisterSingletonInstance("WildOS.SystemDialogs.Backend", 1, 0, "Security", security);
    qmlRegisterSingletonInstance("WildOS.SystemDialogs.Backend", 1, 0, "Prompts", prompts);
    qmlRegisterSingletonInstance("WildOS.SystemDialogs.Backend", 1, 0, "Installs", installs);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);

    if (!preview.isEmpty()) {
        const QString backdrop = parser.value(backdropOption);
        engine.setInitialProperties({
            {QStringLiteral("board"), preview},
            {QStringLiteral("backdrop"), backdrop.isEmpty() ? QString() : QUrl::fromLocalFile(QFileInfo(backdrop).absoluteFilePath()).toString()},
        });
        if (preview.startsWith(QLatin1String("permission"))) {
            const QString kind = preview.section(QLatin1Char('-'), 1);
            agent->demo(kind.isEmpty() ? QStringLiteral("verified") : kind);
        }
        // The install card follows whatever is installing, or a stand-in
        // service (packages/wildos-system-dialogs/tools/fake-installs).
        if (preview == QLatin1String("installs")) {
            installs->watch();
            // --demo details or --demo compact opens or closes the
            // details once the card is up, as the links would.
            const QString demo = parser.value(demoOption);
            if (!demo.isEmpty()) {
                QTimer::singleShot(2800, installs, [installs, demo] {
                    installs->setDetails(demo == QLatin1String("details"));
                });
            }
        }
        engine.loadFromModule("WildOS.SystemDialogs", "Preview");
        app.setQuitOnLastWindowClosed(true);
        const QString grab = parser.value(grabOption);
        if (!grab.isEmpty() && !engine.rootObjects().isEmpty()) {
            // Long enough for a new install to pass its quiet moment and
            // for the card's motion to settle.
            QTimer::singleShot(3400, &app, [&engine, grab] {
                if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                    window->grabWindow().save(grab);
                }
                QCoreApplication::quit();
            });
        }
        return app.exec();
    }

    if (session) {
        auto *service = new DialogsService(&app);
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.registerObject(QString::fromLatin1(DialogsService::objectPath), service, QDBusConnection::ExportScriptableSlots);
        if (!bus.registerService(QString::fromLatin1(DialogsService::serviceName))) {
            qWarning("wildos-dialogs: another session service is already running");
            return 0;
        }
        QObject::connect(service, &DialogsService::securityRequested, security, &Security::show);
        QObject::connect(service, &DialogsService::restartRequested, prompts, &Prompts::showRestart);
        QObject::connect(service, &DialogsService::windowsShutdownRequested, prompts, &Prompts::askWindowsShutdown);
        QObject::connect(service, &DialogsService::windowsDevicesRequested, prompts, &Prompts::askWindowsDevices);
        QObject::connect(service, &DialogsService::windowsStartingRequested, prompts, &Prompts::windowsStarting);
        QObject::connect(service, &DialogsService::windowsStartingDone, prompts, &Prompts::windowsStartingDone);
        QObject::connect(service, &DialogsService::stickyKeysShortcutRequested, prompts, &Prompts::stickyKeysShortcut);
        QObject::connect(service, &DialogsService::gameReadyRequested, prompts, &Prompts::askGameReady);
        // Ctrl+Alt+Del is loaded now, so it opens at once however busy the
        // PC is. The permission prompt and the other prompts are made when
        // one is needed and dropped a minute after the last closes (OnDemand).
        engine.loadFromModule("WildOS.SystemDialogs", "SecurityScreen");
        // Once shown, the screen keeps buffers the size of the display for
        // the rest of the session, about 150 MB at 4K. A minute after it
        // closes it is swapped for a new copy that has never been shown, so
        // it still opens at once but holds none.
        QPointer<QObject> securityScreen = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().constLast();
        auto *securitySwap = new QTimer(&app);
        securitySwap->setSingleShot(true);
        securitySwap->setInterval(60 * 1000);
        QObject::connect(security, &Security::openChanged, securitySwap, [security, securitySwap] {
            if (security->isOpen()) {
                securitySwap->stop();
            } else {
                securitySwap->start();
            }
        });
        QObject::connect(securitySwap, &QTimer::timeout, &app, [&engine, security, securityScreen]() mutable {
            if (security->isOpen()) {
                return;
            }
            delete securityScreen.data();
            QQmlComponent component(&engine);
            component.loadFromModule("WildOS.SystemDialogs", "SecurityScreen");
            securityScreen = component.create();
            if (!securityScreen) {
                qWarning("wildos-dialogs: SecurityScreen did not load: %s", qPrintable(component.errorString()));
            }
            QTimer::singleShot(0, [] { malloc_trim(0); });
        });
        auto *permission = new OnDemand(&engine, "PermissionPrompt", [agent] { return agent->active(); }, &app);
        QObject::connect(agent, &Agent::activeChanged, permission, &OnDemand::update);
        auto *promptWindow = new OnDemand(&engine, "PromptWindow", [prompts] {
            return !prompts->showing().isEmpty() && prompts->showing() != QLatin1String("restartcountdown");
        }, &app);
        QObject::connect(prompts, &Prompts::showingChanged, promptWindow, &OnDemand::update);
        // The countdown before a restart covers every screen, above full
        // screen apps and games, so it cannot go unseen.
        auto *restartScreen = new OnDemand(&engine, "RestartScreen", [prompts] { return prompts->showing() == QLatin1String("restartcountdown"); }, &app);
        QObject::connect(prompts, &Prompts::showingChanged, restartScreen, &OnDemand::update);
        // The install card: made when an install shows, dropped a minute
        // after it goes.
        auto *installsWindow = new OnDemand(&engine, "InstallsWindow", [installs] { return installs->shown(); }, &app);
        QObject::connect(installs, &Installs::shownChanged, installsWindow, &OnDemand::update);
        installs->watch();
        auto *devices = new Devices(prompts, &app);
        QObject::connect(service, &DialogsService::printerNoticeRequested, devices, &Devices::printerNotice);
        agent->start();
        prompts->watch();
        devices->watch();
        return app.exec();
    }

    const QString demo = parser.value(demoOption);
    if (mode == QLatin1String("permission")) {
        engine.loadFromModule("WildOS.SystemDialogs", "PermissionPrompt");
        agent->demo(demo.isEmpty() ? QStringLiteral("verified") : demo);
        QObject::connect(agent, &Agent::activeChanged, &app, [agent] {
            if (!agent->active()) {
                QCoreApplication::quit();
            }
        });
    } else if (mode == QLatin1String("security")) {
        engine.loadFromModule("WildOS.SystemDialogs", "SecurityScreen");
        security->setQuitOnClose(true);
        security->show();
    } else {
        engine.loadFromModule("WildOS.SystemDialogs", "PromptWindow");
        if (demo.startsWith(QLatin1String("countdown"))) {
            engine.loadFromModule("WildOS.SystemDialogs", "RestartScreen");
        }
        if (!demo.isEmpty()) {
            prompts->demo(demo);
        } else if (mode == QLatin1String("restart")) {
            prompts->showRestart();
        } else if (mode == QLatin1String("windows-mode")) {
            prompts->windowsMode(parser.value(idOption), parser.value(nameOption), parser.value(iconOption), parser.value(targetOption));
        } else {
            bool ok = false;
            const qint64 pid = parser.value(pidOption).toLongLong(&ok);
            if (!ok || pid <= 0) {
                return 1;
            }
            const QString host = parser.value(hostOption);
            prompts->notResponding(pid, parser.value(appOption), parser.value(captionOption), parser.value(widOption),
                                   host.isEmpty() || host == QLatin1String("localhost"));
        }
        QObject::connect(prompts, &Prompts::showingChanged, &app, [prompts] {
            if (prompts->showing().isEmpty()) {
                QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            }
        });
    }
    return app.exec();
}
