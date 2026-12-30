#define _GNU_SOURCE
#include "backend/device/bluez_retry.h"
#include "backend/device/radio_ipc.h"
#include "pgs_paths.h"
#include "wlan.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static volatile sig_atomic_t stopping;
static void stop(int sig)
{
    (void)sig;
    stopping = 1;
}

static int listen_local(const char * path)
{
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if(!path || g_strlcpy(addr.sun_path, path, sizeof(addr.sun_path)) >= sizeof(addr.sun_path)) return -1;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if(fd < 0) return -1;
    unlink(path);
    if(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) || listen(fd, 12)) {
        close(fd);
        return -1;
    }
    return fd;
}

static void connect_manager(bluez_t * b)
{
    if(b->manager && !g_dbus_connection_is_closed(b->bus)) return;
    g_clear_object(&b->manager);
    if(b->bus && !g_dbus_connection_is_closed(b->bus)) g_dbus_connection_close_sync(b->bus, NULL, NULL);
    g_clear_object(&b->bus);
#ifdef PGS_BT_FIXTURE
    const char * address = g_getenv("PGS_BT_FIXTURE");
#else
    g_autofree char * address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SYSTEM, b->quit, NULL);
#endif
    if(!address) return;
    b->bus = g_dbus_connection_new_for_address_sync(
        address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL,
        b->quit, NULL);
    if(!b->bus) return;
    g_dbus_connection_set_exit_on_close(b->bus, FALSE);
    b->manager = g_dbus_object_manager_client_new_sync(b->bus, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
                                                       "org.bluez", "/", NULL, NULL, NULL, b->quit, NULL);
}

/* Only the init script may start the daemon. It serializes starts and
 * rechecks the administrator's enabled flag and the actual executable. */
static void recover(bluez_t * b, const bluez_report_t * report)
{
#ifdef PGS_BT_FIXTURE
    const char * enabled  = g_getenv("PGS_TEST_RADIO_ENABLED");
    const char * launcher = g_getenv("PGS_TEST_RADIO_LAUNCHER");
    if(!enabled || !launcher) return;
#else
    const char * enabled      = RADIO_DIR "/bluetooth.enabled";
    const char * launcher     = "/etc/init.d/S40bluetoothd";
#endif
    static gint64 next;
    static unsigned failures;
    static gint64 healthy;
    gint64 now = g_get_monotonic_time();
    if(report->status != BT_SERVICE_DOWN) {
        if(!healthy) healthy = now;
        if(now - healthy >= 60000000) failures = 0;
        next = 0;
        return;
    }
    healthy = 0;
    if(!b->manager || !b->bus || g_dbus_connection_is_closed(b->bus) || access(enabled, F_OK)) return;
    if(!next) next = now + 2000000;
    if(now < next) return;
    unsigned delay = MIN(60u, 3u << MIN(failures, 5u));
    next           = now + delay * G_USEC_PER_SEC;
    failures++;
    char * argv[] = {(char *)launcher, "recover", NULL};
    g_spawn_async("/", argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
}

static bool command(bluez_policy_t * policy, const bluez_report_t * report, const radio_request_t * req)
{
    if(!policy || !report->enabled || req->key[64] || strspn(req->key, "0123456789abcdef") != 64) return false;
    const bluez_peer_t * peer = NULL;
    for(int i = 0; i < BT_CAPACITY; i++) {
        const bluez_peer_t * d = &report->peers[i];
        if(!d->paired || strcmp(req->key, d->key)) continue;
        if(peer) return false;
        peer = d;
    }
    if(!peer) return false;
    switch(req->action) {
        case '+':
        case '-': return !bluez_policy_set(policy, peer, req->action == '+');
        case 'P':
        case 'R': bluez_policy_manual(policy, peer, req->action == 'P'); return true;
        default: return false;
    }
}

static bool receive_request(int fd, radio_request_t * request)
{
    struct ucred cred;
    socklen_t len      = sizeof(cred);
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) && len == sizeof(cred) && cred.uid == geteuid() &&
           poll(&wait, 1, 100) > 0 && recv(fd, request, sizeof(*request), MSG_TRUNC) == sizeof(*request);
}

int main(void)
{
    umask(0077);
#ifdef PGS_BT_FIXTURE
    const char * path = g_getenv("PGS_RADIO_TEST_SOCKET");
    if(!path || !g_getenv("PGS_BT_FIXTURE") || !g_getenv("PGS_DATA_DIR")) return 1;
#else
    const char * path         = RADIO_SOCKET;
    if(geteuid() != 0 || (mkdir(RADIO_DIR, 0700) && errno != EEXIST)) return 1;
    struct stat dir;
    if(lstat(RADIO_DIR, &dir) || !S_ISDIR(dir.st_mode) || dir.st_uid || (dir.st_mode & 0077)) return 1;
    g_setenv("PGS_DATA_DIR", "/userdata/pgs", TRUE);
    g_setenv("PGS_SHARE_DIR", "/usr/lib/pgs", TRUE);
#endif
    g_autofree char * lockname = g_strconcat(path, ".lock", NULL);
    int lock                   = open(lockname, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) return 1;
    int listener = listen_local(path);
    if(listener < 0) return 1;
    signal(SIGTERM, stop);
    signal(SIGINT, stop);

    g_autoptr(GMainContext) context = g_main_context_new();
    g_main_context_push_thread_default(context);
    g_autofree bluez_t * b               = g_new0(bluez_t, 1);
    b->quit                              = g_cancellable_new();
    g_autofree bluez_report_t * current  = g_new0(bluez_report_t, 1);
    g_autofree bluez_report_t * previous = g_new0(bluez_report_t, 1);
    g_autofree radio_status_t * states   = g_new0(radio_status_t, BT_CAPACITY);
    g_autoptr(GAsyncQueue) queue         = g_async_queue_new();
    bluez_policy_t * policy              = NULL;
    gint suspended                       = 0;
    gint64 load_at                       = 0;
#ifndef PGS_BT_FIXTURE
    GThread * wlan = g_thread_new("pgs-wlan", radio_wlan, b->quit);
#endif
    while(!stopping) {
        struct pollfd poller = {.fd = listener, .events = POLLIN};
        int client = poll(&poller, 1, 500) > 0 ? accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK) : -1;
        radio_request_t req = {0};
        if(client >= 0 && !receive_request(client, &req)) {
            close(client);
            continue;
        }
        if(!policy && g_get_monotonic_time() >= load_at) {
            /* Keep existing per-device choices when upgrading the UI. Never
             * seed system storage from an absent or invalid bundle. */
            if(pgs_paths_init("setting")) policy = bluez_policy_open();
            load_at = g_get_monotonic_time() + 10000000;
        }
        connect_manager(b);
        for(int i = 0; i < 128 && g_main_context_iteration(context, FALSE); i++) {
        }
        g_autoptr(GDBusProxy) adapter = bluez_adapter(b, current);
        if(current->enabled) bluez_devices(b, adapter, previous, current);
        recover(b, current);
        bool ok = client >= 0 && req.action != '?' && command(policy, current, &req);
        if(policy) bluez_policy_update(policy, b, adapter, current, queue, &suspended);
        if(client >= 0) {
            if(req.action == '?' && policy) {
                for(int i = 0; i < BT_CAPACITY; i++) {
                    memcpy(states[i].key, current->peers[i].key, sizeof(states[i].key));
                    states[i].retry = current->peers[i].retry;
                }
                send(client, states, sizeof(*states) * BT_CAPACITY, MSG_NOSIGNAL);
            } else
                send(client, ok ? "1" : "0", 1, MSG_NOSIGNAL);
            close(client);
        }
        bluez_report_t * swap = previous;
        previous              = current;
        current               = swap;
    }
    close(listener);
    unlink(path);
    g_cancellable_cancel(b->quit);
#ifndef PGS_BT_FIXTURE
    g_thread_join(wlan);
#endif
    if(policy) bluez_policy_close(policy);
    g_clear_object(&b->manager);
    if(b->bus && !g_dbus_connection_is_closed(b->bus)) g_dbus_connection_close_sync(b->bus, NULL, NULL);
    g_clear_object(&b->bus);
    g_clear_object(&b->quit);
    while(g_main_context_iteration(context, FALSE)) {
    }
    g_main_context_pop_thread_default(context);
    close(lock);
    return 0;
}
