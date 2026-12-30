#define _GNU_SOURCE
#include "theme_restart.h"
#include <unistd.h>

#if defined(PC_SIM) && PC_SIM
#include <linux/close_range.h>

void theme_restart(void)
{
    /* Standalone SDL has no desktop to relaunch us. Replace the process
     * image without carrying any open media, X11 or input handles across. */
    if(!close_range(3, ~0u, CLOSE_RANGE_CLOEXEC)) execl("/proc/self/exe", "pgs_keyboard", (char *)NULL);
}
#else
#include "pgs_utils.h"
#include "pgs_wake.h"
#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>

enum { OLD_APP = 3 };

void theme_restart(void)
{
    /* A normal handover kills the caller. Leave only a pidfd with a
     * short-lived helper: no DRM, input, service or media descriptors. */
    int app = syscall(SYS_pidfd_open, getpid(), 0);
    if(app < 0) return;
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    if(!err) {
        pid_t child;
        char * argv[] = {"pgs_keyboard", "--theme-relaunch", NULL};
        err           = posix_spawn_file_actions_adddup2(&actions, app, OLD_APP);
        if(!err) err = posix_spawn_file_actions_addclosefrom_np(&actions, OLD_APP + 1);
        if(!err) err = posix_spawn(&child, "/proc/self/exe", &actions, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(app);
    if(!err) pgs_cleanup_reboot();
}

static unsigned long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool installed(const char * path, const char * exe, struct stat * st)
{
    struct stat running;
    return !lstat(path, st) && S_ISREG(st->st_mode) && !stat(exe, &running) && st->st_dev == running.st_dev &&
           st->st_ino == running.st_ino;
}

/* Use the same one-shot, inode-bound request as the package launcher.
 * Only the desktop can activate a fresh foreground and transfer DRM. */
int theme_relaunch_after_exit(void)
{
    struct pollfd old = {.fd = OLD_APP, .events = POLLIN};
    if(poll(&old, 1, 4000) != 1 || !(old.revents & POLLIN)) return 1;
    close(OLD_APP);

    const char name[]       = "\0pgs.menu.launch.v1";
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    memcpy(addr.sun_path, name, sizeof(name) - 1);
    int gate = pgs_wake_open();
    if(gate < 0) return 1;
    unsigned long long until = now_ms() + 3500;
    int fd;
    for(;;) {
        if(now_ms() >= until) return 1;
        fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if(fd < 0) return 1;
        if(!connect(fd, (struct sockaddr *)&addr, offsetof(struct sockaddr_un, sun_path) + sizeof(name) - 1)) break;
        if(errno != ECONNREFUSED) return 1;
        close(fd);
        usleep(50000);
    }
    struct ucred peer;
    socklen_t size = sizeof(peer);
    if(getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) || peer.uid) return 1;
    /* Unplugged input leaves the gate unclaimed. The verified desktop
     * still enforces foreground ownership when it accepts the request. */
    pid_t owner = pgs_wake_owner(gate);
    if(owner < 0 || (owner && owner != peer.pid)) return 1;
    struct stat st;
    char exe[48], packet[128];
    snprintf(exe, sizeof(exe), "/proc/%ld/exe", (long)peer.pid);
    if(!installed("/usr/lib/pgs/apps/menu/pgs_menu", exe, &st) ||
       !installed("/usr/lib/pgs/apps/keyboard/pgs_keyboard", "/proc/self/exe", &st))
        return 1;
    int n = snprintf(packet, sizeof(packet), "keyboard %llu %llu %llu", (unsigned long long)st.st_dev,
                     (unsigned long long)st.st_ino, now_ms() + 1500);
    /* Never repeat a sent request, even if the reply is lost. */
    if(send(fd, packet, n, MSG_NOSIGNAL) != n) return 1;
    struct pollfd reply = {.fd = fd, .events = POLLIN};
    return poll(&reply, 1, 8000) != 1 || recv(fd, packet, sizeof(packet), 0) != 2 || memcmp(packet, "OK", 2);
}
#endif
