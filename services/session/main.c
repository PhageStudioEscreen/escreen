/* dbus-run-session must follow the desktop session, not a disposable launcher.
 * The app protocol deliberately kills the previous process on handoff. */
#include <fcntl.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <stdio.h>
#include <sys/file.h>
#include <unistd.h>

#define BUS "org.freedesktop.DBus"
#define BUS_PATH "/org/freedesktop/DBus"
#define PREFIX "com.pgsapp."
#define MENU PREFIX "menu"
#define MENU_PATH "/com/pgsapp/menu"

static GMainLoop * loop;
static GDBusConnection * bus;
static guint recovery;
static gboolean activating;

static gboolean reconcile(gpointer unused);

static void schedule_recovery(guint ms)
{
    if(!recovery) recovery = g_timeout_add(ms, reconcile, NULL);
}

static void activated(GObject * object, GAsyncResult * result, gpointer unused)
{
    (void)unused;
    g_autoptr(GError) error   = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, &error);
    activating                = FALSE;
    if(!reply) {
        g_warning("Cannot activate desktop: %s", error->message);
        schedule_recovery(3000);
    }
}

static void activate(const char * name)
{
    activating = TRUE;
    g_dbus_connection_call(bus, BUS, BUS_PATH, BUS, "StartServiceByName", g_variant_new("(su)", name, 0),
                           G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 5000, NULL, activated, NULL);
}

static GVariant * request(const char * method, GVariant * args)
{
    return g_dbus_connection_call_sync(bus, BUS, BUS_PATH, BUS, method, args, NULL, G_DBUS_CALL_FLAGS_NONE, 1000, NULL,
                                       NULL);
}

/* A handover can drop both names briefly. Recheck the live registry after
 * the grace period instead of treating every menu exit as a crash. */
static gboolean reconcile(gpointer unused)
{
    (void)unused;
    recovery = 0;
    if(activating) return G_SOURCE_REMOVE;
    g_autoptr(GVariant) names = request("ListNames", NULL);
    if(!names) {
        schedule_recovery(1000);
        return G_SOURCE_REMOVE;
    }
    gboolean menu                = FALSE;
    g_autoptr(GVariantIter) iter = NULL;
    const char * name;
    g_variant_get(names, "(as)", &iter);
    while(g_variant_iter_next(iter, "&s", &name)) {
        if(!strcmp(name, MENU))
            menu = TRUE;
        else if(g_str_has_prefix(name, PREFIX))
            return G_SOURCE_REMOVE;
    }
    if(menu) {
        /* A suspended menu can survive an unsuccessful app launch. */
        g_dbus_connection_call(bus, MENU, MENU_PATH, MENU, "States", g_variant_new("(ii)", 1, 0), NULL,
                               G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, NULL, NULL, NULL);
    } else {
        activate(MENU);
    }
    return G_SOURCE_REMOVE;
}

static void owner_changed(GDBusConnection * conn, const char * sender, const char * path, const char * interface,
                          const char * signal, GVariant * args, gpointer data)
{
    (void)conn;
    (void)sender;
    (void)path;
    (void)interface;
    (void)signal;
    (void)data;
    const char *name, *old, *owner;
    g_variant_get(args, "(&s&s&s)", &name, &old, &owner);
    if(g_str_has_prefix(name, PREFIX) && *old && !*owner) schedule_recovery(750);
}

static gboolean stop(gpointer unused)
{
    (void)unused;
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

int main(void)
{
    const char * dir = g_getenv("PGS_SESSION_DIR");
    if(!dir || !g_path_is_absolute(dir)) return 1;
    g_autofree char * pidfile = g_build_filename(dir, "pid", NULL);
    int fd                    = open(pidfile, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if(fd < 0 || flock(fd, LOCK_EX | LOCK_NB)) return 1;

    bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if(!bus) return 1;
    loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, stop, NULL);
    g_unix_signal_add(SIGINT, stop, NULL);
    g_dbus_connection_signal_subscribe(bus, BUS, BUS, "NameOwnerChanged", BUS_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                       owner_changed, NULL, NULL);
    if(ftruncate(fd, 0) || dprintf(fd, "%ld\n", (long)getpid()) < 0) return 1;
    reconcile(NULL);
    g_main_loop_run(loop);
    g_object_unref(bus);
    g_main_loop_unref(loop);
    unlink(pidfile);
    close(fd);
    return 0;
}
