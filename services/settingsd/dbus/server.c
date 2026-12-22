#define _GNU_SOURCE
#include "display.h"
#include "guard.h"
#include "wire.h"
#include "interface.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct
{
    GDBusConnection * bus;
    store_t store;
    char * epoch;
    display_t display;
    uint64_t display_sequence;
    GAsyncQueue * requests;
    int stopping;
    int heartbeat;
} server_t;

static const char * const states[] = {"Ready", "Recovered", "NeedsReset", "ReadOnly", "Uncertain"};

static GVariant * keys(unsigned mask)
{
    GVariantBuilder array;
    g_variant_builder_init(&array, G_VARIANT_TYPE_STRING_ARRAY);
    for(int i = 0; i < PREF_COUNT; i++)
        if(mask & PREF_BIT(i)) g_variant_builder_add(&array, "s", pref_fields[i].name);
    return g_variant_builder_end(&array);
}

static void notify(server_t * server, unsigned mask)
{
    g_dbus_connection_emit_signal(server->bus, NULL, SETTINGS_OBJECT, SETTINGS_BUS, "Changed",
                                  g_variant_new("(su@as)", server->epoch, server->store.current.revision, keys(mask)),
                                  NULL);
}

static gboolean reload_storage(gpointer data)
{
    server_t * server = data;
    store_t * s       = &server->store;
    if(server->epoch && !store_reload_needed(s)) return G_SOURCE_CONTINUE;
    store_t next;
    store_load(&next);
    if(server->epoch && next.state == UNCERTAIN && s->state == UNCERTAIN && next.mount == s->mount) {
        store_close(&next);
        return G_SOURCE_CONTINUE;
    }
    if(server->epoch && !display_stop(&server->display))
        g_printerr("settingsd: display restore failed during storage reload\n");
    store_close(s);
    *s = next;
    g_free(server->epoch);
    server->epoch = g_uuid_string_random();
    display_start(&server->display, s, server->heartbeat);
    server->display_sequence = display_snapshot(&server->display).sequence;
    notify(server, 0);
    return G_SOURCE_CONTINUE;
}

typedef struct
{
    bool apply, reset;
} access_t;
#ifdef SETTINGS_TEST
static bool test_flag(const char * name)
{
    return access(name, F_OK) == 0;
}
#endif

static bool permissions(GDBusConnection * bus, const char * sender, access_t * access)
{
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetConnectionUnixUser",
        g_variant_new("(s)", sender), G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    if(!reply) return false;
    guint32 uid;
    g_variant_get(reply, "(u)", &uid);
#ifdef SETTINGS_TEST
    access->apply = uid == geteuid() && !test_flag("deny-apply");
    access->reset = uid == geteuid() && !test_flag("deny-reset");
#else
    /* Development image: only the trusted root identity may write/reset.
     * No claims about isolation between different apps sharing that UID. */
    access->apply = uid == 0;
    access->reset = uid == 0;
#endif
    return true;
}

static unsigned writable(const store_t * s)
{
    if(s->state != READY && s->state != RECOVERED) return 0;
    return s->internal ? PREF_ALL : PREF_ALL & ~PREF_BATTERY;
}

static GVariant * snapshot(server_t * server, access_t access)
{
    store_t * s = &server->store;
    GVariantBuilder caps, excluded;
    g_variant_builder_init(&caps, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_init(&excluded, G_VARIANT_TYPE("a(si)"));
    for(unsigned i = 0; i < s->mic.count; i++)
        g_variant_builder_add(&excluded, "(si)", s->mic.excluded[i].card, s->mic.excluded[i].device);
    pgs_display_t display = display_snapshot(&server->display);
    g_variant_builder_add(&caps, "{sv}", "display", display_pack(&display));
    g_variant_builder_add(&caps, "{sv}", "battery.internal", g_variant_new_boolean(s->internal));
    g_variant_builder_add(&caps, "{sv}", "microphone.policy_valid", g_variant_new_boolean(s->mic.loaded));
    g_variant_builder_add(&caps, "{sv}", "microphone.excluded_inputs", g_variant_builder_end(&excluded));
    return g_variant_new("(suusss@a{sv}a{sv}@asb)", server->epoch, PREF_SCHEMA, s->current.revision, states[s->state],
                         s->source, s->reason, pref_dictionary(&s->current, strcmp(s->source, "none") ? PREF_ALL : 0),
                         &caps, keys(access.apply ? writable(s) : 0),
                         access.reset && s->state != READ_ONLY && s->state != UNCERTAIN);
}

static const char * commit(server_t * server, GVariant * params, bool reset)
{
    store_t * s = &server->store;
    const char * epoch;
    uint32_t revision;
    g_variant_get_child(params, 0, "&s", &epoch);
    g_variant_get_child(params, 1, "u", &revision);
    if(strcmp(epoch, server->epoch) || revision != s->current.revision) return "Conflict";
    if(s->state == UNCERTAIN) return "CommitUncertain";
    if(s->state == READ_ONLY || (!reset && !writable(s))) return "ReadOnly";
    preferences_t next = s->current;
    if(!reset) {
        g_autoptr(GVariant) patch = g_variant_get_child_value(params, 2);
        unsigned mask;
        if(!pref_unpack(patch, &next, &mask) || !mask ||
           ((mask & PREF_BIT(PREF_BRIGHTNESS)) && !(mask & PREF_BIT(PREF_DIM))))
            return "InvalidChange";
        if(mask & ~writable(s)) return "AccessDenied";
    }
    const char * error = store_prepare(s, &next, reset);
    if(error) {
        if(s->state == READ_ONLY) display_finish(&server->display, s, false);
        return error;
    }
    unsigned mask = pref_diff(&s->current, &next);
    if(!mask && !reset) return NULL;
    if((mask & PREF_LEVELS) && !display_prepare(&server->display, &next)) return "HardwareFailed";
    error = store_publish(s, &next, reset);
    display_finish(&server->display, s, !error);
    return error;
}

static void complete(server_t * server, GDBusMethodInvocation * call)
{
    const char * method   = g_dbus_method_invocation_get_method_name(call);
    const char * sender   = g_dbus_method_invocation_get_sender(call);
    GVariant * params     = g_dbus_method_invocation_get_parameters(call);
    GDBusConnection * bus = server->bus;
    store_t * s           = &server->store;
    access_t access;
    const char * error = NULL;
    bool reset         = !strcmp(method, "Reset");
    if(!server->epoch)
        error = "NotReady";
    else if(!permissions(bus, sender, &access))
        error = "AccessDenied";
    else if(!strcmp(method, "GetSnapshot")) {
        g_dbus_method_invocation_return_value(call, snapshot(server, access));
        return;
    } else if(!(reset ? access.reset : access.apply))
        error = "AccessDenied";
    else {
        preferences_t before = s->current;
        store_state_t state  = s->state;
        error                = commit(server, params, reset);
        unsigned mask        = pref_diff(&before, &s->current);
        uint64_t seq         = display_snapshot(&server->display).sequence;
        if(mask || s->state != state || seq != server->display_sequence) notify(server, mask);
        server->display_sequence = seq;
    }
    if(error) {
        g_autofree char * id = g_strconcat(SETTINGS_ERROR, error, NULL);
        g_dbus_method_invocation_return_dbus_error(call, id, error);
    } else {
#ifdef SETTINGS_TEST
        if(test_flag("drop-reply")) {
            g_object_unref(call);
            return;
        }
#endif
        g_dbus_method_invocation_return_value(call, g_variant_new("(u)", s->current.revision));
    }
}

typedef struct
{
    GDBusMethodInvocation * call;
    gint64 deadline;
} request_t;

/* The GLib dispatch loop never waits for a UID query, fsync or panel. */
static void dispatch(GDBusConnection * bus, const char * sender, const char * path, const char * iface,
                     const char * method, GVariant * params, GDBusMethodInvocation * call, gpointer data)
{
    (void)bus;
    (void)sender;
    (void)path;
    (void)iface;
    (void)method;
    (void)params;
    server_t * server = data;
    if(g_async_queue_length(server->requests) >= 32) {
        g_dbus_method_invocation_return_dbus_error(call, SETTINGS_ERROR "NotReady", "NotReady");
        return;
    }
    request_t * r = g_new(request_t, 1);
    r->call       = call;
    r->deadline   = g_get_monotonic_time() + 1500000;
    g_async_queue_push(server->requests, r);
}

static gpointer process(gpointer data)
{
    server_t * server = data;
    gint64 next       = 0;
    while(!g_atomic_int_get(&server->stopping)) {
        gint64 now = g_get_monotonic_time();
        if(now >= next) {
            reload_storage(server);
            next = now + G_USEC_PER_SEC;
        }
        uint64_t seq = display_snapshot(&server->display).sequence;
        if(seq != server->display_sequence) {
            server->display_sequence = seq;
            notify(server, 0);
        }
        request_t * r = g_async_queue_timeout_pop(server->requests, 100000);
        if(!r) continue;
        if(g_atomic_int_get(&server->stopping) || g_get_monotonic_time() > r->deadline)
            g_dbus_method_invocation_return_dbus_error(r->call, SETTINGS_ERROR "NotReady", "NotReady");
        else
            complete(server, r->call);
        g_free(r);
    }
    request_t * pending;
    while((pending = g_async_queue_try_pop(server->requests))) {
        g_dbus_method_invocation_return_dbus_error(pending->call, SETTINGS_ERROR "NotReady", "NotReady");
        g_free(pending);
    }
    if(server->epoch && !display_stop(&server->display)) {
        g_printerr("settingsd: display restore failed during shutdown\n");
        return GINT_TO_POINTER(GUARD_RESTORE_FAILED);
    }
    return NULL;
}

static gboolean stop(gpointer data)
{
    g_main_loop_quit(data);
    return G_SOURCE_CONTINUE;
}

static void closed(GDBusConnection * bus, gboolean vanished, GError * error, gpointer data)
{
    (void)bus;
    (void)vanished;
    (void)error;
    stop(data);
}

int main(int argc, char ** argv)
{
#ifdef SETTINGS_TEST
    const char * root = g_getenv("PGS_TEST_ROOT");
    if(!root || !*root || !g_getenv("PGS_TEST_BUS_ADDRESS") || chdir(root) || access(".fixture", F_OK)) return 2;
#else
    if(chdir("/")) return 2;
#endif
    umask(0077);
    int lock = open("run/pgs-settingsd.lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if(lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) return 2;
    int heartbeat = -1;
    if(argc == 2 && !strcmp(argv[1], "--supervise")) {
        int result = guard_start(&heartbeat);
        if(result >= 0) return result;
    } else if(argc != 1)
        return 2;
    g_autoptr(GMainLoop) loop      = g_main_loop_new(NULL, FALSE);
    g_autoptr(GDBusConnection) bus = settings_connect(NULL);
    if(!bus) {
        g_printerr("settingsd: bus unavailable\n");
        return 2;
    }
    server_t server = {.bus = bus, .store.dir = -1};
    g_signal_connect(bus, "closed", G_CALLBACK(closed), loop);
    g_autoptr(GDBusNodeInfo) node     = g_dbus_node_info_new_for_xml(SETTINGS_XML, NULL);
    const GDBusInterfaceVTable vtable = {.method_call = dispatch};
    if(!node ||
       !g_dbus_connection_register_object(bus, SETTINGS_OBJECT, node->interfaces[0], &vtable, &server, NULL, NULL))
        return 2;
    g_autoptr(GVariant) result = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", SETTINGS_BUS, 4u), G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    unsigned reply = 0;
    if(result) g_variant_get(result, "(u)", &reply);
    if(reply != 1) return 2;
    g_unix_signal_add(SIGTERM, stop, loop);
    g_unix_signal_add(SIGINT, stop, loop);
    server.requests  = g_async_queue_new();
    server.heartbeat = heartbeat;
    GThread * thread = g_thread_new("settings-io", process, &server);
    g_main_loop_run(loop);
    g_atomic_int_set(&server.stopping, 1);
    int exit_status = GPOINTER_TO_INT(g_thread_join(thread));
    g_async_queue_unref(server.requests);
    store_close(&server.store);
    g_free(server.epoch);
    g_dbus_connection_close_sync(bus, NULL, NULL);
    close(lock);
    return exit_status;
}
