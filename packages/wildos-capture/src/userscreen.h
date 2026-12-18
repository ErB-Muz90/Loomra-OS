#pragma once

#include <QByteArray>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>

#include <climits>

// The screen for something the system puts up (a permission prompt, the
// screenshot toolbar): the one the person is using, as Windows puts its
// prompts in front of you. Qt's own primary screen on Wayland is only the
// first output KWin lists, which can be a portrait overflow screen nobody
// looks at (#262). wildos-system-dialogs and wildos-capture each carry a
// copy of this file.
namespace UserScreen
{
// The connector KWin gives priority 1 in Display settings, read from KWin's
// own record of the layouts it has seen. The layout matching the screens
// plugged in now wins; `connected` is their connector names.
inline QString firstByPriority(const QByteArray &kwinOutputConfig, const QStringList &connected)
{
    const QJsonArray sections = QJsonDocument::fromJson(kwinOutputConfig).array();
    QJsonArray outputs;
    QJsonArray setups;
    for (const QJsonValue &section : sections) {
        const QString name = section.toObject().value(QLatin1String("name")).toString();
        if (name == QLatin1String("outputs")) {
            outputs = section.toObject().value(QLatin1String("data")).toArray();
        } else if (name == QLatin1String("setups")) {
            setups = section.toObject().value(QLatin1String("data")).toArray();
        }
    }
    const QSet<QString> want(connected.cbegin(), connected.cend());
    for (const QJsonValue &setup : std::as_const(setups)) {
        QSet<QString> names;
        QString first;
        int best = INT_MAX;
        for (const QJsonValue &entry : setup.toObject().value(QLatin1String("outputs")).toArray()) {
            const QJsonObject o = entry.toObject();
            const int index = o.value(QLatin1String("outputIndex")).toInt(-1);
            if (index < 0 || index >= outputs.size()) {
                continue;
            }
            const QString connector = outputs.at(index).toObject().value(QLatin1String("connectorName")).toString();
            if (!o.value(QLatin1String("enabled")).toBool(true)) {
                continue;
            }
            names.insert(connector);
            const int priority = o.value(QLatin1String("priority")).toInt(INT_MAX);
            if (priority < best) {
                best = priority;
                first = connector;
            }
        }
        if (!first.isEmpty() && names == want) {
            return first;
        }
    }
    return {};
}

inline QScreen *named(const QString &name)
{
    if (name.isEmpty()) {
        return nullptr;
    }
    const auto screens = QGuiApplication::screens();
    for (QScreen *screen : screens) {
        if (screen->name() == name) {
            return screen;
        }
    }
    return nullptr;
}

// KWin's active output: the screen under the pointer, or with "Active
// screen follows mouse" turned off, the one with the focused window.
inline QString kwinActiveOutput()
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"),
                                                       QStringLiteral("activeOutputName"));
    const QDBusReply<QString> reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 500);
    return reply.isValid() ? reply.value() : QString();
}

inline QScreen *current()
{
    const auto screens = QGuiApplication::screens();
    if (screens.size() <= 1) {
        return QGuiApplication::primaryScreen();
    }
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (QScreen *screen = named(kwinActiveOutput())) {
            return screen;
        }
        QStringList connected;
        for (QScreen *screen : screens) {
            connected << screen->name();
        }
        QFile config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kwinoutputconfig.json"));
        if (config.open(QIODevice::ReadOnly)) {
            if (QScreen *screen = named(firstByPriority(config.readAll(), connected))) {
                return screen;
            }
        }
    } else if (QScreen *screen = QGuiApplication::screenAt(QCursor::pos())) {
        return screen;
    }
    return QGuiApplication::primaryScreen();
}
}
