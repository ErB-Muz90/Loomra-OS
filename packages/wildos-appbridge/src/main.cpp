#include "appimage.h"
#include "bridge.h"
#include "runfile.h"
#include "winapps.h"

#include <QCommandLineParser>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QTextStream>
#include <QUrl>

namespace
{
QString localPath(const QString &argument)
{
    return argument.startsWith(QLatin1String("file:")) ? QUrl(argument).toLocalFile() : argument;
}

// An AppImage handed over as a Windows program, by Open with or an older
// file manager, goes to its own installer.
bool isAppImage(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray head = file.read(11);
    return head.size() == 11 && head.startsWith("\x7f" "ELF") && head.at(8) == 'A' && head.at(9) == 'I' && (head.at(10) == 1 || head.at(10) == 2);
}
}

int main(int argc, char *argv[])
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Loomra OS App Bridge: opens Windows programs"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("The Windows program or installer to open."));
    QCommandLineOption listOption(QStringLiteral("list"), QStringLiteral("Print the installed Windows apps as JSON."));
    QCommandLineOption tidyOption(QStringLiteral("tidy"), QStringLiteral("Remove the Start entries of Windows apps installed with Wine, which no longer runs."));
    QCommandLineOption removeOption(QStringLiteral("remove"), QStringLiteral("Remove the installed Windows app with this id."), QStringLiteral("id"));
    QCommandLineOption backdropOption(QStringLiteral("backdrop"), QStringLiteral("Draw the dialog over this picture in a 1440 by 900 window, for previews."),
                                      QStringLiteral("image"));
    QCommandLineOption appImageOption(QStringLiteral("appimage"), QStringLiteral("Open the installer for an AppImage."));
    QCommandLineOption safeBoxOption(QStringLiteral("safe-box"), QStringLiteral("Offer to run the AppImage in the safe box."));
    QCommandLineOption infoOption(QStringLiteral("appimage-info"), QStringLiteral("Print what an AppImage says about itself as JSON."));
    QCommandLineOption installOption(QStringLiteral("appimage-install"), QStringLiteral("Install an AppImage without a window."));
    QCommandLineOption runOption(QStringLiteral("run"), QStringLiteral("Ask before running a Linux program, script or installer, then run it."));
    parser.addOptions({listOption, removeOption, tidyOption, backdropOption, appImageOption, safeBoxOption, infoOption, installOption, runOption});

    // The command-line modes run without a window, so they are handled
    // before a GUI application exists.
    {
        QCoreApplication core(argc, argv);
        core.setApplicationName(QStringLiteral("wildos-appbridge"));
        core.setApplicationVersion(QStringLiteral(WILDOS_APPBRIDGE_VERSION));
        parser.process(core);
        if (parser.isSet(listOption)) {
            QTextStream(stdout) << QJsonDocument(WinApps::list()).toJson();
            return 0;
        }
        if (parser.isSet(tidyOption)) {
            WinApps::tidy();
            return 0;
        }
        if (parser.isSet(removeOption)) {
            return WinApps::remove(parser.value(removeOption)) ? 0 : 1;
        }
        if (parser.positionalArguments().isEmpty()) {
            parser.showHelp(1);
        }
        if (parser.isSet(infoOption) || parser.isSet(installOption)) {
            QTemporaryDir dir;
            const AppImageInfo info = AppImageFiles::read(localPath(parser.positionalArguments().constFirst()), dir.path());
            if (parser.isSet(infoOption)) {
                QTextStream(stdout) << QJsonDocument(info.toJson()).toJson();
                return 0;
            }
            if (!AppImageFiles::canRunHere(info)) {
                QTextStream(stderr) << "Not an AppImage for this PC\n";
                return 1;
            }
            QString placed;
            const QString error = AppImageFiles::install(info, [](int) {}, &placed);
            QTextStream(error.isEmpty() ? stdout : stderr) << (error.isEmpty() ? placed : error) << '\n';
            return error.isEmpty() ? 0 : 1;
        }
    }

    // The installed copy itself, opened from Applications, just runs.
    const QString file = localPath(parser.positionalArguments().constFirst());
    const bool runPrompt = parser.isSet(runOption) && !isAppImage(file);
    const bool appImage = !runPrompt && (parser.isSet(appImageOption) || isAppImage(file));
    if (appImage && parser.value(backdropOption).isEmpty()) {
        QCoreApplication core(argc, argv);
        if (AppImageFiles::isInstalledCopy(file)) {
            AppImageFiles::run(file);
            return 0;
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("wildos-appbridge"));
    app.setOrganizationDomain(QStringLiteral("wildos.io"));
    app.setApplicationDisplayName(QStringLiteral("Windows app"));
    app.setApplicationVersion(QStringLiteral(WILDOS_APPBRIDGE_VERSION));
    app.setDesktopFileName(QStringLiteral("org.wildos.appbridge"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("wildos-windows-app")));

    if (runPrompt) {
        app.setApplicationDisplayName(QStringLiteral("Run"));
        app.setDesktopFileName(QStringLiteral("org.wildos.runfile"));
        app.setWindowIcon(QIcon::fromTheme(QStringLiteral("application-x-executable")));
        RunFile::setFile(file, parser.isSet(safeBoxOption));
    } else if (appImage) {
        app.setApplicationDisplayName(QStringLiteral("App installer"));
        app.setDesktopFileName(QStringLiteral("org.wildos.appimage"));
        app.setWindowIcon(QIcon::fromTheme(QStringLiteral("system-software-install")));
        AppImageSetup::setFile(file, parser.isSet(safeBoxOption));
    } else {
        Bridge::setFile(file);
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlApplicationEngine engine;
    const QString backdrop = parser.value(backdropOption);
    engine.setInitialProperties({
        {QStringLiteral("backdrop"), backdrop.isEmpty() ? QString() : QUrl::fromLocalFile(QFileInfo(backdrop).absoluteFilePath()).toString()},
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);
    engine.loadFromModule("WildOS.AppBridge", runPrompt ? "RunWindow" : appImage ? "AppImageWindow" : "Main");
    return app.exec();
}
