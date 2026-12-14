#include "arranging.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace
{

const QString service = QStringLiteral("org.kde.KWin");
const QString path = QStringLiteral("/Tiling");
const QString interface = QStringLiteral("org.kde.KWin.Tiling");
const QString configGroup = QStringLiteral("WildOS Tiling");
const QString layoutsGroup = QStringLiteral("WildOS Tiling Layouts");

// The plugin's own order (wildos-shell tiling/arrange.cpp layoutKinds()).
const QStringList kinds = {
    QStringLiteral("MasterStack"), QStringLiteral("Columns"), QStringLiteral("CenterTile"),
    QStringLiteral("Stacked"),     QStringLiteral("Monocle"), QStringLiteral("AutoGrid"), QStringLiteral("Emerge"),
};

KSharedConfigPtr kwinrc()
{
    KSharedConfigPtr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"));
    config->reparseConfiguration();
    return config;
}

}

Arranging::Arranging(QObject *parent)
    : QObject(parent)
{
    QDBusConnection::sessionBus().connect(service, path, interface, QStringLiteral("layoutChanged"), this, SLOT(layoutChanged(QString)));
    refresh();
}

void Arranging::refresh()
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("currentLayout"));
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_running = !QDBusPendingReply<QString>(*watcher).isError();
        bump();
    });
}

void Arranging::layoutChanged(const QString &)
{
    m_running = true;
    bump();
}

void Arranging::bump()
{
    ++m_revision;
    Q_EMIT changed();
}

void Arranging::reconfigure()
{
    auto message = QDBusMessage::createMethodCall(service, QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"), QStringLiteral("reconfigure"));
    QDBusConnection::sessionBus().asyncCall(message);
}

bool Arranging::on() const
{
    const KConfigGroup layouts = kwinrc()->group(layoutsGroup);
    for (const QString &key : layouts.keyList()) {
        if (layouts.readEntry(key, QString()) != QLatin1String("Off")) {
            return true;
        }
    }
    return false;
}

bool Arranging::gaps() const
{
    return kwinrc()->group(configGroup).readEntry("Gaps", true);
}

void Arranging::setGaps(bool on)
{
    if (on == gaps()) {
        return;
    }
    KSharedConfigPtr config = kwinrc();
    config->group(configGroup).writeEntry("Gaps", on);
    config->sync();
    reconfigure();
    bump();
}

QString Arranging::stripDirection() const
{
    return kwinrc()->group(configGroup).readEntry("StripDirection", QStringLiteral("Auto"));
}

void Arranging::setStripDirection(const QString &direction)
{
    if (direction == stripDirection()
        || !QStringList{QStringLiteral("Auto"), QStringLiteral("Sideways"), QStringLiteral("UpAndDown")}.contains(direction)) {
        return;
    }
    KSharedConfigPtr config = kwinrc();
    config->group(configGroup).writeEntry("StripDirection", direction);
    config->sync();
    reconfigure();
    bump();
}

QStringList Arranging::allLayouts() const
{
    return kinds;
}

QStringList Arranging::enabledLayouts() const
{
    const QStringList saved = kwinrc()->group(configGroup).readEntry("EnabledLayouts", QStringList());
    QStringList out;
    for (const QString &kind : kinds) {
        if (saved.isEmpty() || saved.contains(kind)) {
            out.append(kind);
        }
    }
    return out.isEmpty() ? kinds : out;
}

void Arranging::setLayoutEnabled(const QString &kind, bool enabled)
{
    if (!kinds.contains(kind)) {
        return;
    }
    QStringList list = enabledLayouts();
    if (enabled && !list.contains(kind)) {
        list.append(kind);
    } else if (!enabled) {
        // The key needs at least one layout to step to.
        if (list.size() <= 1) {
            return;
        }
        list.removeAll(kind);
    }
    QStringList ordered;
    for (const QString &k : kinds) {
        if (list.contains(k)) {
            ordered.append(k);
        }
    }
    KSharedConfigPtr config = kwinrc();
    config->group(configGroup).writeEntry("EnabledLayouts", ordered);
    config->sync();
    reconfigure();
    bump();
}

QStringList Arranging::floatApps() const
{
    return kwinrc()->group(configGroup).readEntry("FloatApps", QStringList());
}

void Arranging::addFloatApp(const QString &appId)
{
    QString id = appId;
    if (id.endsWith(QLatin1String(".desktop"))) {
        id.chop(8);
    }
    QStringList list = floatApps();
    if (id.isEmpty() || list.contains(id, Qt::CaseInsensitive)) {
        return;
    }
    list.append(id);
    KSharedConfigPtr config = kwinrc();
    config->group(configGroup).writeEntry("FloatApps", list);
    config->sync();
    reconfigure();
    bump();
}

void Arranging::removeFloatApp(const QString &appId)
{
    QStringList list = floatApps();
    if (list.removeAll(appId) == 0) {
        return;
    }
    KSharedConfigPtr config = kwinrc();
    config->group(configGroup).writeEntry("FloatApps", list);
    config->sync();
    reconfigure();
    bump();
}

QString Arranging::layoutFor(const QString &desktopId, const QString &outputName) const
{
    const QString kind = kwinrc()->group(layoutsGroup).readEntry(desktopId + QLatin1Char('|') + outputName, QString());
    return kinds.contains(kind) ? kind : QStringLiteral("Off");
}

void Arranging::setLayout(const QString &desktopId, const QString &outputName, const QString &kind)
{
    if (desktopId.isEmpty() || outputName.isEmpty() || (kind != QLatin1String("Off") && !kinds.contains(kind))) {
        return;
    }
    if (m_running) {
        // The plugin saves it, and moves the windows at once.
        auto message = QDBusMessage::createMethodCall(service, path, interface, QStringLiteral("setLayoutFor"));
        message << desktopId << outputName << kind;
        auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            watcher->deleteLater();
            bump();
        });
        return;
    }
    KSharedConfigPtr config = kwinrc();
    KConfigGroup layouts = config->group(layoutsGroup);
    const QString key = desktopId + QLatin1Char('|') + outputName;
    if (kind == QLatin1String("Off")) {
        layouts.deleteEntry(key);
    } else {
        layouts.writeEntry(key, kind);
    }
    config->sync();
    bump();
}

void Arranging::turnOff()
{
    const KConfigGroup layouts = kwinrc()->group(layoutsGroup);
    for (const QString &key : layouts.keyList()) {
        setLayout(key.section(QLatin1Char('|'), 0, 0), key.section(QLatin1Char('|'), 1), QStringLiteral("Off"));
    }
}
