#include "proxy_wire.h"

#define BUS "org.freedesktop.DBus"
#define PATH "/org/freedesktop/DBus"

/* Only the private desktop activation environment changes. Never edit init,
 * the system bus, login shells, existing processes, or the user's routing. */
static GDBusConnection *desktop, *settings;
static guint retry, changed, owner;
static guint delay = 1;
static guint startup_timer;
static void (*start_desktop)(void);

static gboolean start_once(gpointer unused)
{
    (void)unused;
    startup_timer = 0;
    start_desktop();
    return G_SOURCE_REMOVE;
}

static bool publish(const pgs_proxy_config_t * c)
{
    bool socks = c->enabled && c->type == PGS_PROXY_SOCKS5;
    g_autofree char * url =
        c->enabled ? g_strdup_printf("%s://%s:%u", socks ? "socks5h" : "http", c->host, c->port) : NULL;
    GVariantBuilder env;
    g_variant_builder_init(&env, G_VARIANT_TYPE("a{ss}"));
    const char * const names[] = {"http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY"};
    for(unsigned i = 0; i < G_N_ELEMENTS(names); i++) g_variant_builder_add(&env, "{ss}", names[i], url ? url : "");
    /* dbus-daemon cannot unset variables. Empty both cases, including
     * curl's fallback, so a disabled or changed proxy cannot leak through. */
    g_variant_builder_add(&env, "{ss}", "all_proxy", "");
    g_variant_builder_add(&env, "{ss}", "ALL_PROXY", "");
    g_variant_builder_add(&env, "{ss}", "no_proxy", "localhost,127.0.0.1,::1,[::1]");
    g_variant_builder_add(&env, "{ss}", "NO_PROXY", "localhost,127.0.0.1,::1,[::1]");
    g_variant_builder_add(&env, "{ss}", "PGS_SOCKS5", socks ? "1" : "");
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(desktop, BUS, PATH, BUS, "UpdateActivationEnvironment",
                                                            g_variant_new("(a{ss})", &env), G_VARIANT_TYPE("()"),
                                                            G_DBUS_CALL_FLAGS_NONE, 500, NULL, NULL);
    return reply != NULL;
}

static gboolean refresh(gpointer unused);

static void invalidate(GDBusConnection * bus, const char * sender, const char * path, const char * iface,
                       const char * signal, GVariant * args, gpointer data)
{
    (void)sender;
    (void)path;
    (void)iface;
    (void)signal;
    (void)args;
    (void)data;
    if(bus != settings) return;
    if(retry) g_source_remove(retry);
    retry = g_idle_add(refresh, NULL);
}

static void disconnect_settings(void)
{
    if(!settings) return;
    g_dbus_connection_signal_unsubscribe(settings, changed);
    g_dbus_connection_signal_unsubscribe(settings, owner);
    g_signal_handlers_disconnect_by_data(settings, &settings);
    g_clear_object(&settings);
}

static void closed(GDBusConnection * bus, gboolean vanished, GError * error, gpointer data)
{
    (void)vanished;
    (void)error;
    (void)data;
    if(bus == settings) {
        disconnect_settings();
        if(!retry) retry = g_timeout_add_seconds(1, refresh, NULL);
    }
}

static gboolean refresh(gpointer unused)
{
    (void)unused;
    retry = 0;
    if(!settings && (settings = settings_connect(NULL))) {
        g_signal_connect(settings, "closed", G_CALLBACK(closed), &settings);
        changed = g_dbus_connection_signal_subscribe(settings, SETTINGS_BUS, PROXY_IFACE, "Changed", PROXY_PATH, NULL,
                                                     G_DBUS_SIGNAL_FLAGS_NONE, invalidate, NULL, NULL);
        owner   = g_dbus_connection_signal_subscribe(settings, BUS, BUS, "NameOwnerChanged", PATH, SETTINGS_BUS,
                                                     G_DBUS_SIGNAL_FLAGS_NONE, invalidate, NULL, NULL);
    }
    g_autoptr(GVariant) reply = settings ? g_dbus_connection_call_sync(settings, SETTINGS_BUS, PROXY_PATH, PROXY_IFACE,
                                                                       "GetProxy", NULL, G_VARIANT_TYPE(PROXY_REPLY),
                                                                       G_DBUS_CALL_FLAGS_NO_AUTO_START, 500, NULL, NULL)
                                         : NULL;
    pgs_proxy_snapshot_t state;
    if(reply && proxy_unpack(reply, &state) && publish(&state.config)) {
        delay = 1;
        if(startup_timer) {
            g_source_remove(startup_timer);
            start_once(NULL);
        }
    } else {
        /* A transient service outage isn't a request to disable the proxy. */
        retry = g_timeout_add_seconds(delay, refresh, NULL);
        delay = MIN(delay * 2, 30u);
    }
    return G_SOURCE_REMOVE;
}

void session_proxy_start(GDBusConnection * bus, void (*start)(void))
{
    desktop       = bus;
    start_desktop = start;
    refresh(NULL);
    /* S31 starts in the background. With a saved profile, allow its first
     * snapshot to arrive before restoring the foreground app. The pathname
     * is only a startup hint: configuration always comes from settingsd. */
    const char * dir       = g_getenv("PGS_DATA_DIR");
    g_autofree char * path = dir ? g_build_filename(dir, "system", "proxy.json", NULL) : NULL;
    if(retry && path && g_file_test(path, G_FILE_TEST_EXISTS))
        startup_timer = g_timeout_add(1000, start_once, NULL);
    else
        start_once(NULL);
}

void session_proxy_stop(void)
{
    if(startup_timer) g_source_remove(startup_timer);
    if(retry) g_source_remove(retry);
    disconnect_settings();
}
