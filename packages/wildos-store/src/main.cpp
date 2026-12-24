#include "catalog.h"
#include "localpackage.h"
#include "network.h"
#include "storeapp.h"
#include "themeiconprovider.h"
#include "timing.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>

namespace
{
const QString serviceName = QStringLiteral("org.wildos.Store");
const QString objectPath = QStringLiteral("/Store");
const QString interfaceName = QStringLiteral("org.wildos.Store");
}

// A second "wildos-store --app x" (from Start, Welcome or the .exe handler)
// brings the open Store forward on that app instead of opening another one.
class Remote : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Store")

public:
    explicit Remote(QQmlApplicationEngine *engine)
        : QObject(engine)
        , m_engine(engine)
    {
    }

public Q_SLOTS:
    Q_SCRIPTABLE void show(const QString &app, const QString &search, const QString &page)
    {
        const auto roots = m_engine->rootObjects();
        if (roots.isEmpty()) {
            return;
        }
        QObject *root = roots.constFirst();
        QMetaObject::invokeMethod(root, "openTarget", Q_ARG(QVariant, app), Q_ARG(QVariant, search), Q_ARG(QVariant, page));
        if (auto window = qobject_cast<QQuickWindow *>(root)) {
            if (window->visibility() == QWindow::Minimized) {
                window->showNormal();
            }
            window->show();
            window->raise();
            window->requestActivate();
        }
    }

private:
    QQmlApplicationEngine *m_engine;
};

namespace
{
// The screen scale the Store last opened at, so pictures are fetched at the
// size it will ask for.
const QString scaleKey = QStringLiteral("prefetch/scale");

QString prefetchStamp()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/wildos-store/prefetched");
}

// wildos-store --prefetch, from wildos-store-prefetch.timer: fetches the
// screenshots and remote icons of the apps the Store shows first into its
// picture cache, so pages open with their pictures in place even the first
// time. Pictures already there are skipped; a changed picture has a new
// address, so a kept copy never goes stale. Runs at most once a day, never
// on a metered connection, and exits when done.
int prefetch(QGuiApplication &app)
{
    const QFileInfo stamp(prefetchStamp());
    if (stamp.exists() && stamp.lastModified().secsTo(QDateTime::currentDateTime()) < 20 * 3600) {
        return 0;
    }
    if (QNetworkInformation::loadDefaultBackend()) {
        const QNetworkInformation *net = QNetworkInformation::instance();
        if (net->isMetered() || net->reachability() == QNetworkInformation::Reachability::Disconnected) {
            return 0;
        }
    }
    // An open Store fetches what it shows itself, and two processes should
    // not write the same cache.
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered(serviceName)) {
        return 0;
    }

    const double scale = std::max(1.0, QSettings().value(scaleKey, 1.0).toDouble());
    Catalog::setCataloguesOnly(true);
    auto catalog = new Catalog(&app);
    StoreNetworkAccessManager network;
    QStringList queue;
    int running = 0;
    int fetched = 0;

    const auto finish = [&] {
        QDir().mkpath(QFileInfo(prefetchStamp()).absolutePath());
        QFile file(prefetchStamp());
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QByteArray::number(fetched));
        }
        qCInfo(lcStore) << "prefetch:" << fetched << "pictures checked";
        app.quit();
    };
    std::function<void()> next = [&] {
        while (running < 4 && !queue.isEmpty()) {
            QNetworkReply *reply = network.get(QNetworkRequest(QUrl(queue.takeFirst())));
            ++running;
            QObject::connect(reply, &QNetworkReply::finished, &app, [&, reply] {
                reply->readAll();
                reply->deleteLater();
                --running;
                ++fetched;
                next();
            });
        }
        if (running == 0 && queue.isEmpty()) {
            finish();
        }
    };

    // The catalogues are read in full first: the quick snapshot has no
    // screenshots.
    auto poll = new QTimer(&app);
    const qint64 began = storeClock();
    QObject::connect(poll, &QTimer::timeout, &app, [&, poll] {
        if (!catalog->isComplete() && storeClock() - began < 180000) {
            return;
        }
        poll->stop();
        for (const QString &key : catalog->showcaseApps()) {
            StoreApp *a = catalog->app(key);
            if (!a) {
                continue;
            }
            // As the app page sizes them (AppPage.qml): 262 points high.
            const QVariantList shots = a->screenshots();
            for (const QVariant &shot : shots) {
                const QVariantMap m = shot.toMap();
                const int w = m.value(QStringLiteral("width")).toInt();
                const int h = m.value(QStringLiteral("height")).toInt();
                const int natural = w > 0 && h > 0 ? qRound(262.0 * w / h) : 466;
                const QString url = catalog->pickImage(m.value(QStringLiteral("images")).toList(), qRound(natural * scale), qRound(262 * scale));
                if (url.startsWith(QLatin1String("http")) && !queue.contains(url)) {
                    queue << url;
                }
            }
            const QString icon = a->iconSource();
            if (icon.startsWith(QLatin1String("http")) && !queue.contains(icon)) {
                queue << icon;
            }
        }
        next();
    });
    poll->start(500);
    return app.exec();
}
}

int main(int argc, char *argv[])
{
    storeClock();
    // The prefetch draws nothing, and may run before any screen is up.
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--prefetch") == 0 && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }
    QGuiApplication app(argc, argv);
    qCInfo(lcStore) << "timing: application up at" << storeClock() << "ms";
    app.setApplicationName(QStringLiteral("wildos-store"));
    app.setOrganizationDomain(QStringLiteral("wildos.io"));
    app.setApplicationDisplayName(QStringLiteral("Store"));
    app.setApplicationVersion(QStringLiteral(WILDOS_STORE_VERSION));
    app.setDesktopFileName(QStringLiteral("org.wildos.store"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("org.wildos.store"), QIcon::fromTheme(QStringLiteral("plasmadiscover"))));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Loomra OS Store"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption appOption(QStringLiteral("app"), QStringLiteral("Open the page of this app (an AppStream ID, package or Flathub ID)."),
                                 QStringLiteral("id"));
    QCommandLineOption searchOption(QStringLiteral("search"), QStringLiteral("Search for this text."), QStringLiteral("text"));
    QCommandLineOption pageOption(QStringLiteral("page"), QStringLiteral("Open discover, swap, create, work, play, develop, categories, windowsapps, updates, library or settings."), QStringLiteral("page"));
    QCommandLineOption prefetchOption(QStringLiteral("prefetch"), QStringLiteral("Fetch the pictures of the apps the Store shows first, then exit."));
    parser.addOption(appOption);
    parser.addOption(searchOption);
    parser.addOption(pageOption);
    parser.addOption(prefetchOption);
    parser.addPositionalArgument(QStringLiteral("url"), QStringLiteral("An appstream: link, or a .deb, .flatpakref or .flatpak file to install."), QStringLiteral("[url]"));
    parser.process(app);
    if (parser.isSet(prefetchOption)) {
        return prefetch(app);
    }

    QString target = parser.value(appOption);
    QString page = parser.value(pageOption);
    const QStringList positional = parser.positionalArguments();
    if (target.isEmpty() && !positional.isEmpty()) {
        target = positional.constFirst();
        // A package file opened from Files or a download gets its own
        // install page, and so does a .flatpakref link from a web page, such
        // as Flathub's Install button (Main.qml takes one for a Flathub app
        // to that app's page instead). The path is made absolute here, since
        // a Store already open elsewhere has another working folder.
        const QString file = LocalPackage::fileArgument(target);
        if (LocalPackage::flathubLink(target) == QLatin1String("flathub") || LocalPackage::isFlathubRepo(file)) {
            // Flathub itself, which is already set up.
            target.clear();
            page = QStringLiteral("discover");
        } else if (!file.isEmpty()) {
            target = file;
            page = QStringLiteral("file");
        }
    }
    const QString search = parser.value(searchOption);

    qCInfo(lcStore) << "timing: options read at" << storeClock() << "ms";
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered(serviceName)) {
        auto message = QDBusMessage::createMethodCall(serviceName, objectPath, interfaceName, QStringLiteral("show"));
        message << target << search << page;
        bus.call(message, QDBus::Block, 5000);
        return 0;
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    qCInfo(lcStore) << "timing: building the window from" << storeClock() << "ms";

    StoreNetworkFactory networkFactory;
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&networkFactory);
    engine.addImageProvider(QStringLiteral("theme"), new ThemeIconProvider);
    engine.setInitialProperties({
        {QStringLiteral("startApp"), target},
        {QStringLiteral("startSearch"), search},
        {QStringLiteral("startPage"), page.isEmpty() ? QStringLiteral("home") : page},
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);
    engine.loadFromModule("WildOS.Store", "Main");
    qCInfo(lcStore) << "timing: window built at" << storeClock() << "ms";

    // The first frame, and the first one drawn once the catalogue is in, are
    // what someone opening the Store waits for. frameSwapped comes from the
    // render thread, hence the atomics.
    if (auto window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        if (window->screen()) {
            QSettings().setValue(scaleKey, window->screen()->devicePixelRatio());
        }
        auto firstFrame = std::make_shared<std::atomic_bool>(false);
        auto filledFrame = std::make_shared<std::atomic_bool>(false);
        auto catalogueIn = std::make_shared<std::atomic_bool>(Catalog::instance() && Catalog::instance()->isReady());
        if (Catalog *catalog = Catalog::instance()) {
            QObject::connect(catalog, &Catalog::readyChanged, window, [catalogueIn] {
                catalogueIn->store(true);
            });
        }
        QObject::connect(window, &QQuickWindow::frameSwapped, window, [firstFrame, filledFrame, catalogueIn] {
            if (!firstFrame->exchange(true)) {
                qCInfo(lcStore) << "timing: first frame at" << storeClock() << "ms";
                if (Catalog *catalog = Catalog::instance()) {
                    QMetaObject::invokeMethod(catalog, &Catalog::startBackgroundWork, Qt::QueuedConnection);
                }
            }
            if (catalogueIn->load() && !filledFrame->exchange(true)) {
                qCInfo(lcStore) << "timing: first frame with the catalogue at" << storeClock() << "ms";
            }
        }, Qt::DirectConnection);
    }

    if (bus.isConnected()) {
        auto remote = new Remote(&engine);
        bus.registerObject(objectPath, remote, QDBusConnection::ExportScriptableSlots);
        bus.registerService(serviceName);
    }

    const int code = app.exec();
    // The name is given up before the Store is taken down, which can take a
    // few seconds: a Store opened again in that time then starts as a new
    // one, instead of handing over to this one and showing nothing.
    if (bus.isConnected()) {
        bus.unregisterService(serviceName);
    }
    return code;
}

#include "main.moc"
