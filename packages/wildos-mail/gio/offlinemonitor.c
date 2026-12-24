/* A network monitor that always reports no network, for Work offline in
 * Loomra OS Mail (src/workoffline.cpp). Nothing uses it unless asked for it
 * by name: Mail points evolution-data-server's network-monitor-gio-name
 * setting at it, and the calendars and address books EDS keeps then stay
 * offline, with changes saved on this PC until Mail goes back online. Its
 * priority is below GIO's own monitors, so it is never anyone's default. */

#include <gio/gio.h>

#define WILDOS_TYPE_OFFLINE_MONITOR (wildos_offline_monitor_get_type())

typedef struct {
    GObject parent;
} WildosOfflineMonitor;

typedef struct {
    GObjectClass parent_class;
} WildosOfflineMonitorClass;

enum {
    PROP_0,
    PROP_NETWORK_AVAILABLE,
    PROP_NETWORK_METERED,
    PROP_CONNECTIVITY,
};

static void wildos_offline_monitor_initable_init(GInitableIface *iface);
static void wildos_offline_monitor_monitor_init(GNetworkMonitorInterface *iface);

G_DEFINE_DYNAMIC_TYPE_EXTENDED(WildosOfflineMonitor, wildos_offline_monitor, G_TYPE_OBJECT, 0,
                               G_IMPLEMENT_INTERFACE_DYNAMIC(G_TYPE_INITABLE, wildos_offline_monitor_initable_init)
                               G_IMPLEMENT_INTERFACE_DYNAMIC(G_TYPE_NETWORK_MONITOR, wildos_offline_monitor_monitor_init))

static void wildos_offline_monitor_init(WildosOfflineMonitor *self)
{
    (void)self;
}

static void wildos_offline_monitor_get_property(GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
    switch (prop_id) {
    case PROP_NETWORK_AVAILABLE:
    case PROP_NETWORK_METERED:
        g_value_set_boolean(value, FALSE);
        break;
    case PROP_CONNECTIVITY:
        g_value_set_enum(value, G_NETWORK_CONNECTIVITY_LOCAL);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void wildos_offline_monitor_class_init(WildosOfflineMonitorClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS(klass);
    object_class->get_property = wildos_offline_monitor_get_property;
    g_object_class_override_property(object_class, PROP_NETWORK_AVAILABLE, "network-available");
    g_object_class_override_property(object_class, PROP_NETWORK_METERED, "network-metered");
    g_object_class_override_property(object_class, PROP_CONNECTIVITY, "connectivity");
}

static void wildos_offline_monitor_class_finalize(WildosOfflineMonitorClass *klass)
{
    (void)klass;
}

static gboolean wildos_offline_monitor_initable(GInitable *initable, GCancellable *cancellable, GError **error)
{
    (void)initable;
    (void)cancellable;
    (void)error;
    return TRUE;
}

static void wildos_offline_monitor_initable_init(GInitableIface *iface)
{
    iface->init = wildos_offline_monitor_initable;
}

static gboolean wildos_offline_monitor_can_reach(GNetworkMonitor *monitor, GSocketConnectable *connectable,
                                                 GCancellable *cancellable, GError **error)
{
    (void)monitor;
    (void)connectable;
    (void)cancellable;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE, "Working offline");
    return FALSE;
}

static void wildos_offline_monitor_can_reach_async(GNetworkMonitor *monitor, GSocketConnectable *connectable,
                                                   GCancellable *cancellable, GAsyncReadyCallback callback,
                                                   gpointer user_data)
{
    (void)connectable;
    GTask *task = g_task_new(monitor, cancellable, callback, user_data);
    g_task_set_source_tag(task, wildos_offline_monitor_can_reach_async);
    g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE, "Working offline");
    g_object_unref(task);
}

static gboolean wildos_offline_monitor_can_reach_finish(GNetworkMonitor *monitor, GAsyncResult *result, GError **error)
{
    g_return_val_if_fail(g_task_is_valid(result, monitor), FALSE);
    return g_task_propagate_boolean(G_TASK(result), error);
}

static void wildos_offline_monitor_monitor_init(GNetworkMonitorInterface *iface)
{
    iface->can_reach = wildos_offline_monitor_can_reach;
    iface->can_reach_async = wildos_offline_monitor_can_reach_async;
    iface->can_reach_finish = wildos_offline_monitor_can_reach_finish;
}

G_MODULE_EXPORT void g_io_module_load(GIOModule *module)
{
    /* Types registered by a module can't go away while objects of them
     * may still exist. */
    g_type_module_use(G_TYPE_MODULE(module));
    wildos_offline_monitor_register_type(G_TYPE_MODULE(module));
    g_io_extension_point_implement(G_NETWORK_MONITOR_EXTENSION_POINT_NAME, WILDOS_TYPE_OFFLINE_MONITOR,
                                   "wildos-work-offline", -100);
}

G_MODULE_EXPORT void g_io_module_unload(GIOModule *module)
{
    (void)module;
}

G_MODULE_EXPORT char **g_io_module_query(void)
{
    char *eps[] = {(char *)G_NETWORK_MONITOR_EXTENSION_POINT_NAME, NULL};
    return g_strdupv(eps);
}
