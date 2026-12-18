#include "workoffline.h"

#include <QJSEngine>
#include <QSettings>

#include <gio/gio.h>

namespace
{
const QString settingKey = QStringLiteral("network/workOffline");
// What EDS's network monitor was set to before Mail pointed it at its own,
// put back when Mail goes online again. Almost always the default, "".
const QString previousKey = QStringLiteral("network/dataServerMonitor");
constexpr char edsSchema[] = "org.gnome.evolution-data-server";
constexpr char monitorKey[] = "network-monitor-gio-name";
// The name gio/offlinemonitor.c registers under.
constexpr char offlineMonitor[] = "wildos-work-offline";
}

WorkOffline *WorkOffline::instance()
{
    static auto *self = new WorkOffline;
    return self;
}

WorkOffline *WorkOffline::create(QQmlEngine *, QJSEngine *)
{
    WorkOffline *self = instance();
    QJSEngine::setObjectOwnership(self, QJSEngine::CppOwnership);
    return self;
}

WorkOffline::WorkOffline(QObject *parent)
    : QObject(parent)
    , m_active(QSettings().value(settingKey, false).toBool())
{
    // Set again at every start, so a Mail that ended without going back
    // online, or a setting changed while EDS's was edited by hand, agree.
    applyToDataServer(m_active);
}

void WorkOffline::setActive(bool active)
{
    if (active == m_active) {
        return;
    }
    m_active = active;
    QSettings().setValue(settingKey, active);
    applyToDataServer(active);
    Q_EMIT activeChanged();
}

void WorkOffline::holdForThisRun()
{
    if (!m_active) {
        m_active = true;
        Q_EMIT activeChanged();
    }
}

void WorkOffline::applyToDataServer(bool offline)
{
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(source, edsSchema, TRUE) : nullptr;
    if (!schema) {
        return;
    }
    g_settings_schema_unref(schema);
    GSettings *settings = g_settings_new(edsSchema);
    gchar *current = g_settings_get_string(settings, monitorKey);
    const bool ours = g_strcmp0(current, offlineMonitor) == 0;
    if (offline && !ours) {
        QSettings().setValue(previousKey, QString::fromUtf8(current));
        g_settings_set_string(settings, monitorKey, offlineMonitor);
    } else if (!offline && ours) {
        QSettings mine;
        g_settings_set_string(settings, monitorKey, mine.value(previousKey).toString().toUtf8().constData());
        mine.remove(previousKey);
    }
    g_free(current);
    g_settings_sync();
    g_object_unref(settings);
}
