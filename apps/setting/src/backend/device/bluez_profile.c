#include "backend/device/bluez.h"

#include <string.h>
#include <unistd.h>

/* Rockchip's BlueZ 5.77 patch adds a string to these three methods.
 * Inspect the actual owner and object before writing; do not retry a
 * failed operation under a guessed signature. */
static bool address_argument(GDBusInterfaceInfo * iface, const char * name, bool * required)
{
    GDBusMethodInfo * method = g_dbus_interface_info_lookup_method(iface, name);
    if(!method) return false;
    GDBusArgInfo ** args = method->in_args;
    *required            = args && args[0];
    return !*required || (!args[1] && !strcmp(args[0]->signature, "s"));
}

bool bluez_device_api(bluez_t * b, const char * owner, const char * path, bluez_api_t * api)
{
    g_autoptr(GVariant) response =
        g_dbus_connection_call_sync(b->bus, owner, path, "org.freedesktop.DBus.Introspectable", "Introspect", NULL,
                                    G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, b->quit, NULL);
    if(!response) return false;
    const char * xml;
    g_variant_get(response, "(&s)", &xml);
    g_autoptr(GDBusNodeInfo) node = g_dbus_node_info_new_for_xml(xml, NULL);
    if(!node) return false;
    GDBusInterfaceInfo * iface = g_dbus_node_info_lookup_interface(node, BLUEZ_DEVICE);
    if(!iface) return false;
    bool profile_type    = false;
    api->connect_profile = address_argument(iface, "ConnectProfile", &profile_type) && profile_type;
    return address_argument(iface, "Connect", &api->connect_type) &&
           address_argument(iface, "Disconnect", &api->disconnect_type) &&
           address_argument(iface, "CancelPairing", &api->cancel_type);
}

static bool supports(GDBusProxy * proxy, const char * uuid)
{
    g_autoptr(GVariant) services = g_dbus_proxy_get_cached_property(proxy, "UUIDs");
    if(!services || !g_variant_is_of_type(services, G_VARIANT_TYPE_STRING_ARRAY)) return false;
    GVariantIter iter;
    const char * value;
    g_variant_iter_init(&iter, services);
    while(g_variant_iter_next(&iter, "&s", &value))
        if(!g_ascii_strcasecmp(value, uuid)) return true;
    return false;
}

bool bluez_audio_sink(GDBusProxy * device)
{
    return supports(device, BLUEZ_AUDIO_SINK);
}

GVariant * bluez_connect_args(const bluez_api_t * api, GDBusProxy * device)
{
    /* The Rockchip "auto" bearer can select LE on a dual-mode headset.
     * Only a confirmed A2DP sink needs BR/EDR. Standard BlueZ takes no argument. */
    if(!api->connect_type) return NULL;
    return g_variant_new("(s)", bluez_audio_sink(device) ? "bredr" : "auto");
}

bool bluez_source_ready(GDBusProxy * adapter)
{
    return supports(adapter, BLUEZ_AUDIO_SOURCE);
}

static bool start_audio_source(void)
{
#ifdef PGS_BT_FIXTURE
    /* The private test bus must never start or contact host audio services. */
    return false;
#else
    /* Reuse the firmware daemon, not a process tied to the lifetime of this
     * page. The executable check also excludes an instance still starting. */
    if(access("/bin/bluealsa", X_OK)) return false;
    char * argv[] = {"/sbin/start-stop-daemon", "-S", "-b", "-x", "/bin/bluealsa", "--", "-p", "a2dp-source", NULL};
    char * env[]  = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL=C", NULL};
    return g_spawn_sync("/", argv, env, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL,
                        NULL, NULL);
#endif
}

bool bluez_ensure_source(bluez_t * b, GDBusProxy * adapter, bluez_control_t * control)
{
    if(bluez_source_ready(adapter)) return true;
    g_autoptr(GVariant) reply =
        g_dbus_connection_call_sync(b->bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                    "NameHasOwner", g_variant_new("(s)", "org.bluealsa"), G_VARIANT_TYPE("(b)"),
                                    G_DBUS_CALL_FLAGS_NO_AUTO_START, 1500, b->quit, NULL);
    if(!reply || g_atomic_int_get(&control->cancel)) return false;
    gboolean running;
    g_variant_get(reply, "(b)", &running);
    if(!running && !start_audio_source()) return false;
    /* A running process alone doesn't prove that BlueZ accepted a source. */
    gint64 end             = g_get_monotonic_time() + 3000000;
    GMainContext * context = g_main_context_get_thread_default();
    while(!g_cancellable_is_cancelled(b->quit) && !g_atomic_int_get(&control->cancel) && g_get_monotonic_time() < end) {
        for(int i = 0; i < 64 && g_main_context_iteration(context, FALSE); i++) {
        }
        if(bluez_source_ready(adapter)) return true;
        g_usleep(40000);
    }
    return false;
}

/* An ACL link or a list of remote capabilities is not an audio transport.
 * Match the local role and this exact Device1, not a different headset. */
const char * bluez_audio_transport(bluez_t * b, const char * path)
{
    GList * objects    = g_dbus_object_manager_get_objects(b->manager);
    const char * label = NULL;
    for(GList * it = objects; it; it = it->next) {
        g_autoptr(GDBusInterface) iface = g_dbus_object_get_interface(it->data, "org.bluez.MediaTransport1");
        if(!iface) continue;
        GDBusProxy * transport     = G_DBUS_PROXY(iface);
        g_autoptr(GVariant) device = g_dbus_proxy_get_cached_property(transport, "Device");
        g_autoptr(GVariant) uuid   = g_dbus_proxy_get_cached_property(transport, "UUID");
        if(!device || !g_variant_is_of_type(device, G_VARIANT_TYPE_OBJECT_PATH) ||
           strcmp(path, g_variant_get_string(device, NULL)) || !uuid ||
           !g_variant_is_of_type(uuid, G_VARIANT_TYPE_STRING) ||
           g_ascii_strcasecmp(g_variant_get_string(uuid, NULL), BLUEZ_AUDIO_SOURCE))
            continue;
        g_autoptr(GVariant) codec = g_dbus_proxy_get_cached_property(transport, "Codec");
        label = codec && g_variant_is_of_type(codec, G_VARIANT_TYPE_BYTE) && g_variant_get_byte(codec) == 0
                    ? "A2DP · SBC"
                    : "A2DP";
        break;
    }
    g_list_free_full(objects, g_object_unref);
    return label;
}
