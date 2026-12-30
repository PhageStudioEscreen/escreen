#define _GNU_SOURCE
#include "display.h"
#include "guard.h"
#include "keyboard.h"
#include "keyboard_stream.h"
#include "wire.h"
#include "interface.h"
#include "../proxy/proxy.h"
#include "../clock/clock.h"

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
    uint64_t display_sequence, keyboard_sequence, keyboard_generation;
    keyboard_t keyboard;
    gint64 keyboard_notify;
    pgs_keyboard_indicators_t indicators;
    GAsyncQueue * requests;
    /* Dispatch context only, bounded even if clients continually reconnect. */
    GHashTable * hint_counts;
    gint64 hint_window;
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
    display_start(&server->display, s, server->heartbeat, &server->keyboard.off);
    pgs_display_t current    = display_snapshot(&server->display);
    server->display_sequence = current.sequence;
    keyboard_reset(&server->keyboard, s->keyboard_queries, s->internal);
    server->keyboard_sequence   = 1;
    server->keyboard_generation = 1;
    server->keyboard_notify     = 0;
    clock_reload(s, server->bus, server->epoch);
    notify(server, 0);
    proxy_changed(server->bus, server->epoch, 0);
    return G_SOURCE_CONTINUE;
}

typedef struct
{
    bool apply, reset, query;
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
    access->query = uid == geteuid() && !test_flag("deny-query");
    access->apply = uid == geteuid() && !test_flag("deny-apply");
    access->reset = uid == geteuid() && !test_flag("deny-reset");
#else
    /* Development image: only the trusted root identity may write/reset.
     * No claims about isolation between different apps sharing that UID. */
    access->query = uid == 0;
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
    pgs_display_t display   = display_snapshot(&server->display);
    pgs_keyboard_t keyboard = keyboard_snapshot(&server->keyboard);
    g_variant_builder_add(&caps, "{sv}", "keyboard", keyboard_pack(&keyboard));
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

/* Record exactly the snapshots covered by this signal. A preference or
 * display change can also carry a coalesced keyboard update. */
static void notify_changes(server_t * server, unsigned mask, bool storage_changed)
{
    pgs_display_t display   = display_snapshot(&server->display);
    pgs_keyboard_t keyboard = keyboard_snapshot(&server->keyboard);
    gint64 now              = g_get_monotonic_time();
    bool changed            = keyboard.sequence != server->keyboard_sequence;
    bool urgent             = keyboard.generation != server->keyboard_generation || strcmp(keyboard.sample, "Fresh") ||
                  memcmp(&server->indicators, &keyboard.indicators, sizeof(server->indicators));
    if(!mask && !storage_changed && display.sequence == server->display_sequence &&
       !(changed && (urgent || now >= server->keyboard_notify)))
        return;
    server->display_sequence    = display.sequence;
    server->keyboard_sequence   = keyboard.sequence;
    server->keyboard_generation = keyboard.generation;
    server->indicators          = keyboard.indicators;
    if(changed) server->keyboard_notify = now + G_USEC_PER_SEC;
    notify(server, mask);
}

/* Only an authenticated bus peer can receive the read endpoint. The
 * descriptor travels in the unicast reply, never in a public signal. */
static const char * open_stream(server_t * server, GDBusMethodInvocation * call)
{
    const char * epoch;
    guint64 generation;
    guint streams;
    g_variant_get(g_dbus_method_invocation_get_parameters(call), "(&stu)", &epoch, &generation, &streams);
    if(strcmp(epoch, server->epoch)) return "Conflict";
    if(!(g_dbus_connection_get_capabilities(server->bus) & G_DBUS_CAPABILITY_FLAGS_UNIX_FD_PASSING)) return "NotReady";
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
        server->bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "GetConnectionUnixProcessID", g_variant_new("(s)", g_dbus_method_invocation_get_sender(call)),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    if(!reply) return "AccessDenied";
    guint32 pid;
    g_variant_get(reply, "(u)", &pid);
    int fd             = -1;
    const char * error = keyboard_stream_open(&server->keyboard, pid, generation, streams, &fd);
    if(error) return error;
    g_autoptr(GUnixFDList) fds = g_unix_fd_list_new_from_array(&fd, 1);
    g_dbus_method_invocation_return_value_with_unix_fd_list(call, g_variant_new("(h)", 0), fds);
    return NULL;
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
    else if(!g_strcmp0(g_dbus_method_invocation_get_interface_name(call), CLOCK_IFACE)) {
        error = access.query ? clock_handle(s, server->epoch, access.apply, call) : "AccessDenied";
        if(!error) return;
    } else if(!g_strcmp0(g_dbus_method_invocation_get_interface_name(call), PROXY_IFACE)) {
        error = access.query ? proxy_handle(s, server->epoch, access.apply, call) : "AccessDenied";
        if(!error) return;
    } else if(!strcmp(method, "GetSnapshot")) {
        g_dbus_method_invocation_return_value(call, snapshot(server, access));
        return;
    } else if(!strcmp(method, "OpenKeyboardStream")) {
        error = access.query ? open_stream(server, call) : "AccessDenied";
        if(!error) return;
    } else if(!strcmp(method, "RequestKeyboardRefresh")) {
        const char *epoch, *scope;
        guint64 generation;
        g_variant_get(params, "(&st&s)", &epoch, &generation, &scope);
        if(!access.query)
            error = "AccessDenied";
        else if(strcmp(epoch, server->epoch))
            error = "Conflict";
        else
            error = keyboard_request(&server->keyboard, generation, scope);
        if(!error) {
            g_dbus_method_invocation_return_value(call, g_variant_new("()"));
            return;
        }
    } else if(!(reset ? access.reset : access.apply))
        error = "AccessDenied";
    else {
        preferences_t before = s->current;
        store_state_t state  = s->state;
        error                = commit(server, params, reset);
        unsigned mask        = pref_diff(&before, &s->current);
        notify_changes(server, mask, s->state != state);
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

static bool admit_hint(server_t * server, const char * sender)
{
    gint64 now = g_get_monotonic_time();
    if(now >= server->hint_window) {
        g_hash_table_remove_all(server->hint_counts);
        server->hint_window = now + G_USEC_PER_SEC;
    }
    unsigned count = GPOINTER_TO_UINT(g_hash_table_lookup(server->hint_counts, sender));
    if(count >= 8 || (!count && g_hash_table_size(server->hint_counts) >= 32)) return false;
    g_hash_table_replace(server->hint_counts, g_strdup(sender), GUINT_TO_POINTER(count + 1));
    return true;
}

/* The GLib dispatch loop never waits for a UID query, fsync or panel. */
static void dispatch(GDBusConnection * bus, const char * sender, const char * path, const char * iface,
                     const char * method, GVariant * params, GDBusMethodInvocation * call, gpointer data)
{
    (void)bus;
    (void)path;
    (void)iface;
    (void)params;
    server_t * server = data;
    if(g_async_queue_length(server->requests) >= 32 ||
       ((!strcmp(method, "RequestKeyboardRefresh") || !strcmp(method, "OpenKeyboardStream")) &&
        !admit_hint(server, sender))) {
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
    keyboard_init(&server->keyboard);
    gint64 next = 0;
    while(!g_atomic_int_get(&server->stopping)) {
        gint64 now = g_get_monotonic_time();
        if(now >= next) {
            reload_storage(server);
            next = now + G_USEC_PER_SEC;
        }
        notify_changes(server, 0, false);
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
    bool restored = !server->epoch || display_stop(&server->display);
    keyboard_close(&server->keyboard);
    if(!restored) {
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
    g_autoptr(GDBusNodeInfo) node       = g_dbus_node_info_new_for_xml(SETTINGS_XML, NULL);
    g_autoptr(GDBusNodeInfo) clock_node = g_dbus_node_info_new_for_xml(CLOCK_XML, NULL);
    g_autoptr(GDBusNodeInfo) proxy_node = g_dbus_node_info_new_for_xml(PROXY_XML, NULL);
    const GDBusInterfaceVTable vtable   = {.method_call = dispatch};
    if(!node || !clock_node || !proxy_node ||
       !g_dbus_connection_register_object(bus, CLOCK_PATH, clock_node->interfaces[0], &vtable, &server, NULL, NULL) ||
       !g_dbus_connection_register_object(bus, PROXY_PATH, proxy_node->interfaces[0], &vtable, &server, NULL, NULL) ||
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
    server.hint_counts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    server.requests    = g_async_queue_new();
    server.heartbeat   = heartbeat;
    GThread * thread   = g_thread_new("settings-io", process, &server);
    g_main_loop_run(loop);
    g_atomic_int_set(&server.stopping, 1);
    int exit_status = GPOINTER_TO_INT(g_thread_join(thread));
    g_hash_table_unref(server.hint_counts);
    g_async_queue_unref(server.requests);
    store_close(&server.store);
    g_free(server.epoch);
    g_dbus_connection_close_sync(bus, NULL, NULL);
    close(lock);
    return exit_status;
}
