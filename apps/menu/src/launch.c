/* Only the active desktop may release DRM and hand the session to an app.
 * The package manager requests one installed inode, never an executable path. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "launch.h"

#if !defined(PC_SIM) || !PC_SIM
#include <dbus/dbus.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

static int server = -1;
static int peer = -1;
static DBusPendingCall * activation;
static int waiting_for_suspend;
static unsigned long long expires;
static char target[101];

static unsigned long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void menu_launch_init(void)
{
    const char name[] = "\0pgs.menu.launch.v1";
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    if(geteuid() != 0) return;
    memcpy(addr.sun_path, name, sizeof(name) - 1);
    server = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(server < 0) return;
    if(bind(server, (struct sockaddr *)&addr, offsetof(struct sockaddr_un, sun_path) + sizeof(name) - 1) ||
       listen(server, 2)) {
        close(server);
        server = -1;
    }
}

static int finish(int ok)
{
    if(ok) send(peer, "OK", 2, MSG_NOSIGNAL);
    close(peer);
    peer = -1;
    return ok;
}

static int activate(const char * packet)
{
    unsigned long long dev, ino, deadline;
    char trailing;
    if(sscanf(packet, "%100[a-zA-Z0-9_] %llu %llu %llu%c", target, &dev, &ino, &deadline, &trailing) != 4 ||
       (target[0] >= '0' && target[0] <= '9') || !strcmp(target, "menu") ||
       deadline < now_ms() || deadline > expires) return 0;
    char path[256], service[128];
    snprintf(path, sizeof(path), "/usr/lib/pgs/apps/%s/pgs_%s", target, target);
    struct stat st;
    if(lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_dev != dev || st.st_ino != ino || access(path, X_OK))
        return 0;

    /* Start in background before tearing down the menu. The existing session
     * bus thread dispatches the reply, so a broken .service leaves DRM intact. */
    DBusConnection * bus = dbus_bus_get(DBUS_BUS_SESSION, NULL);
    if(!bus) return 0;
    snprintf(service, sizeof(service), "com.pgsapp.%s", target);
    const char * name = service;
    dbus_uint32_t flags = 0;
    DBusMessage * msg = dbus_message_new_method_call(DBUS_SERVICE_DBUS, DBUS_PATH_DBUS, DBUS_INTERFACE_DBUS,
                                                     "StartServiceByName");
    if(msg) {
        if(dbus_message_append_args(msg, DBUS_TYPE_STRING, &name, DBUS_TYPE_UINT32, &flags, DBUS_TYPE_INVALID))
            dbus_connection_send_with_reply(bus, msg, &activation, 4000);
        dbus_message_unref(msg);
    }
    dbus_connection_unref(bus);
    return activation != NULL;
}

int menu_launch_poll(int foreground, char app[101])
{
    if(server < 0) return 0;
    if(activation) {
        if(!dbus_pending_call_get_completed(activation)) return -1;
        DBusMessage * reply = dbus_pending_call_steal_reply(activation);
        dbus_pending_call_unref(activation);
        activation = NULL;
        dbus_uint32_t code = 0;
        int ok = reply && dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_METHOD_RETURN &&
                 dbus_message_get_args(reply, NULL, DBUS_TYPE_UINT32, &code, DBUS_TYPE_INVALID) &&
                 code == DBUS_START_REPLY_SUCCESS;
        if(reply) dbus_message_unref(reply);
        if(!ok) return finish(0);
        waiting_for_suspend = 1;
        expires = now_ms() + 2500;
    }
    if(waiting_for_suspend) {
        /* Owning a bus name is not enough. pgs_lvgl_init notifies menu that
         * it is ready to take over before waiting for its own foreground. */
        if(foreground && now_ms() < expires) return -1;
        waiting_for_suspend = 0;
        if(foreground) return finish(0);
        strcpy(app, target);
        return finish(1);
    }
    if(!foreground) return 0;
    if(peer < 0) {
        peer = accept4(server, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if(peer < 0) return 0;
        struct ucred cred;
        socklen_t size = sizeof(cred);
        if(getsockopt(peer, SOL_SOCKET, SO_PEERCRED, &cred, &size) || cred.uid != 0) return finish(0);
        expires = now_ms() + 1600;
    }
    char packet[192];
    ssize_t n = recv(peer, packet, sizeof(packet), MSG_TRUNC);
    if(n < 0 && errno == EAGAIN && now_ms() < expires) return 0;
    if(n <= 0 || (size_t)n >= sizeof(packet) || memchr(packet, '\0', n)) return finish(0);
    packet[n] = '\0';
    return activate(packet) ? -1 : finish(0);
}
#endif
