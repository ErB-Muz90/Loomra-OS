#include "edgecore.h"
#include "edgeconfig.h"

#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QQuickWindow>

#include <cstring>

// The widgets on their own. In a Loomra OS session wildos-session runs them
// as a part; this stays for running them without it.
int main(int argc, char *argv[])
{
    // The old user service's ExecCondition, kept for anything still
    // asking: whether Settings has widgets on.
    if (argc > 1 && std::strcmp(argv[1], "--check-enabled") == 0) {
        return EdgeConfig::readEnabled() ? 0 : 1;
    }

    QGuiApplication app(argc, argv);
    app.setOrganizationDomain(QStringLiteral("wildos.org"));
    app.setApplicationName(QStringLiteral("edgewidgets"));
    app.setApplicationDisplayName(QStringLiteral("Widgets"));
    app.setDesktopFileName(QStringLiteral("org.wildos.edgewidgets"));
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQuickWindow::setDefaultAlphaBuffer(true);

    EdgeConfig *config = EdgeConfig::instance();
    // Turned off in Settings, or the file changed any other way.
    QObject::connect(config, &EdgeConfig::settingsChanged, &app, [config] {
        if (!config->enabled()) {
            QCoreApplication::quit();
        }
    });

    QQmlEngine engine;
    if (!EdgeCore::start(&engine)) {
        // Already running, inside wildos-session or on its own: D-Bus
        // reaches that one.
        return 0;
    }
    return app.exec();
}
