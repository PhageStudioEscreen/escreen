#define _GNU_SOURCE
#include "activity.h"
#include "monitor.h"
#include "pgs_wake.h"
#include <glib.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A matching bus number or a name beginning with "serial" is not enough
 * to qualify a wake source. Tie the opened character device to this serdev and
 * require its exact device-tree compatible string, not a substring. */
bool activity_uart_source(const char * phys, unsigned major_no, unsigned minor_no)
{
    if(!phys || strncmp(phys, "serial", 6)) return false;
    const char * p = phys + 6;
    size_t port    = strspn(p, "0123456789");
    if(!port || port > 10 || p[port] != '-') return false;
    p += port + 1;
    size_t index = strspn(p, "0123456789");
    if(!index || index > 10 || p[index]) return false;

    char path[96];
    snprintf(path, sizeof(path), "sys/dev/char/%u:%u", major_no, minor_no);
    g_autofree char * event = realpath(path, NULL);
    snprintf(path, sizeof(path), "sys/bus/serial/devices/%s", phys);
    g_autofree char * serial  = realpath(path, NULL);
    g_autofree char * devices = realpath("sys/devices", NULL);
    if(!event || !serial || !devices || !g_str_has_prefix(serial, devices) || serial[strlen(devices)] != '/' ||
       !g_str_has_prefix(event, serial) || event[strlen(serial)] != '/')
        return false;

    g_autofree char * compatible = g_build_filename(serial, "of_node/compatible", NULL);
    FILE * f                     = fopen(compatible, "rb");
    if(!f) return false;
    char list[512];
    size_t len = fread(list, 1, sizeof(list), f);
    bool valid = len && len < sizeof(list) && feof(f) && !ferror(f) && list[len - 1] == 0;
    fclose(f);
    if(!valid) return false;
    for(size_t i = 0; i < len; i += strlen(list + i) + 1)
        if(!strcmp(list + i, "pgs,hid-over-uart")) return true;
    return false;
}

/* Only bound the tail of a wake gesture, never the duration of sleep.
 * A lost release must not leave all applications locked out forever. */
void activity_finish_wake(activity_t * a, int64_t now)
{
    if(!a->waking) {
        a->release_by = 0;
        return;
    }
    if(!a->release_by) a->release_by = now + 30 * G_USEC_PER_SEC;
    if(a->held && now < a->release_by) return;
    if(a->held) a->last = now;
    activity_release(a);
}

#ifdef SETTINGS_TEST
/* A virtual monotonic clock and input snapshot, never the host's input devices. */
int64_t display_time(void)
{
    long long ms = 0;
    FILE * f     = fopen("clock", "r");
    if(f) {
        if(fscanf(f, "%lld", &ms) != 1 || ms < 0 || ms > INT64_MAX / 1000) ms = 0;
        fclose(f);
    }
    return ms * 1000;
}
void activity_update(activity_t * a, int64_t now)
{
    monitor_update(a, now);
    bool previous = a->reliable, held = a->held;
    a->reliable   = !access("input", F_OK);
    a->safe       = a->reliable && access("busy", F_OK);
    a->foreground = access("legacy", F_OK) ? 1 : 0;
    a->held       = !access("held", F_OK);
    if(previous != a->reliable || held != a->held || a->held || !access("activity", F_OK)) a->last = now;
}
bool activity_shield(activity_t * a, int64_t now)
{
    activity_update(a, now);
    if(a->shielded) return a->safe && !a->waking;
    return a->shielded = a->safe && !a->held && a->last < now;
}
void activity_release(activity_t * a)
{
    a->shielded = a->waking = false;
    a->release_by           = 0;
}
#else
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

int64_t display_time(void)
{
    return g_get_monotonic_time();
}

#define KEY_BYTES ((KEY_CNT + 7) / 8)
static bool bit(const unsigned char * bits, unsigned code)
{
    return bits[code / 8] & (1u << (code % 8));
}

static bool sync_keys(activity_source_t * device)
{
    unsigned char keys[KEY_BYTES] = {0};
    if(ioctl(device->fd, EVIOCGKEY(sizeof(keys)), keys) < 0) return false;
    device->held = false;
    for(unsigned i = 0; i < sizeof(keys); i++)
        if(keys[i]) device->held = true;
    return true;
}

void activity_release(activity_t * a)
{
    if(a->shielded && !pgs_wake_end(a->gate, display_time())) {
        close(a->gate);
        a->gate       = -1;
        a->foreground = 0;
    }
    a->shielded = a->waking = false;
    a->release_by           = 0;
}

static void scan(activity_t * a, int64_t now)
{
    activity_release(a);
    monitor_close(a);
    for(unsigned i = 0; i < a->count; i++)
        if(a->devices[i].fd >= 0) close(a->devices[i].fd);
    /* Arm before enumeration. Retry if udev creates /dev/input late or
     * the watched directory is replaced during service operation. */
    if(a->changes < 0) {
        a->changes      = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        unsigned events = IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_MOVED_FROM | IN_DELETE_SELF | IN_MOVE_SELF;
        if(a->changes >= 0 && inotify_add_watch(a->changes, "/dev/input", events) < 0) {
            close(a->changes);
            a->changes = -1;
        }
    }
    a->count      = 0;
    a->foreground = 0;
    a->last       = now;
    a->safe       = a->changes >= 0;
    a->reliable   = false;
    a->next_scan  = now + G_USEC_PER_SEC;
    DIR * dir     = opendir("/dev/input");
    if(!dir) return;
    struct dirent * e;
    bool complete = true;
    for(;;) {
        errno = 0;
        e     = readdir(dir);
        if(!e) {
            if(errno) complete = false;
            break;
        }
        if(strncmp(e->d_name, "event", 5)) continue;
        int fd = openat(dirfd(dir), e->d_name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
        if(fd < 0) {
            complete = false;
            continue;
        }
        unsigned char keys[KEY_BYTES] = {0};
        struct input_id id;
        char phys[128] = {0};
        struct stat st;
        if(fstat(fd, &st) || !S_ISCHR(st.st_mode) || ioctl(fd, EVIOCGID, &id) < 0 ||
           ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) {
            close(fd);
            complete = false;
            continue;
        }
        bool nav = bit(keys, KEY_ENTER) || bit(keys, KEY_ESC) || bit(keys, KEY_LEFT) || bit(keys, KEY_RIGHT) ||
                   bit(keys, KEY_UP) || bit(keys, KEY_DOWN) || bit(keys, BTN_LEFT) || bit(keys, BTN_TOUCH);
        bool local = bit(keys, KEY_MENU) || bit(keys, KEY_VOLUMEUP) || bit(keys, KEY_VOLUMEDOWN) || bit(keys, KEY_MUTE);
        bool board = id.bustype == BUS_RS232 && ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys) > 0 &&
                     activity_uart_source(phys, major(st.st_rdev), minor(st.st_rdev));
        if(!nav && !local) {
            close(fd);
            continue;
        }
        if(!board && id.bustype != BUS_HOST) {
            if(nav) a->safe = false;
            close(fd);
            continue;
        }
        /* The board keyboard advertises POWER/SLEEP. Leave its delivery
         * to the input daemon intact. Only the foreground UI filters wake.
         * Unqualified navigation and touch still prohibit blanking. */
        if(bit(keys, BTN_TOUCH) || (!board && nav)) a->safe = false;
        if(a->count >= MAX_INPUTS) {
            close(fd);
            complete = false;
            continue;
        }
        int clock                  = CLOCK_MONOTONIC;
        activity_source_t * source = &a->devices[a->count];
        *source                    = (activity_source_t){.fd = fd};
        if(ioctl(fd, EVIOCSCLOCKID, &clock) < 0 || !sync_keys(source)) {
            close(fd);
            complete = false;
            continue;
        }
        if(board && nav) a->reliable = true;
        source->navigation = board && nav;
        source->keyboard   = board && bit(keys, KEY_ENTER);
        a->count++;
    }
    closedir(dir);
    a->reliable = a->reliable && complete;
    a->safe     = a->safe && a->reliable;
    if(a->reliable && a->changes >= 0) a->next_scan = INT64_MAX;
}

static bool drain(activity_source_t * s, activity_t * a, int64_t now)
{
    struct input_event events[32];
    for(unsigned batch = 0; batch < 32; batch++) {
        ssize_t bytes = read(s->fd, events, sizeof(events));
        if(bytes < 0 && errno == EINTR) continue;
        if(bytes < 0 && errno == EAGAIN) return true;
        if(bytes <= 0 || bytes % (ssize_t)sizeof(*events)) return false;
        for(unsigned j = 0; j < (unsigned)bytes / sizeof(*events); j++) {
            const struct input_event * ev = &events[j];
            if(ev->type == EV_SYN && ev->code == SYN_DROPPED) {
                s->dropped = true;
                a->last    = now;
            }
            if(s->dropped) {
                if(ev->type == EV_SYN && ev->code == SYN_REPORT) {
                    if(!sync_keys(s)) return false;
                    s->dropped = false;
                }
                continue;
            }
            if(ev->type == EV_KEY) {
                if(!sync_keys(s)) return false;
            } else if(!(ev->type == EV_REL && ev->value) && !(ev->type == EV_ABS && s->held))
                continue;
            int64_t t = (int64_t)ev->input_event_sec * G_USEC_PER_SEC + ev->input_event_usec;
            a->last   = MAX(a->last, MIN(t, now));
        }
    }
    return false;
}

void activity_update(activity_t * a, int64_t now)
{
    char buf[4096];
    if(a->changes >= 0) {
        ssize_t n = read(a->changes, buf, sizeof(buf));
        if(n > 0) {
            a->next_scan = 0;
            for(size_t i = 0; i + sizeof(struct inotify_event) <= (size_t)n;) {
                struct inotify_event ev;
                memcpy(&ev, buf + i, sizeof(ev));
                if(ev.mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED | IN_UNMOUNT)) {
                    close(a->changes);
                    a->changes = -1;
                    a->safe    = false;
                    break;
                }
                i += sizeof(ev) + ev.len;
            }
        } else if(n == 0 || (errno != EAGAIN && errno != EINTR)) {
            close(a->changes);
            a->changes   = -1;
            a->next_scan = 0;
            a->safe      = false;
        }
    }
    int owner = pgs_wake_owner(a->gate);
    if(a->shielded && (now >= a->next_scan || owner != a->foreground)) {
        /* Hotplug or a foreground exit wakes. Keep the shield until
         * requesting the visible level on the old set of devices. */
        a->last      = now;
        a->waking    = true;
        a->held      = false;
        a->safe      = false;
        a->next_scan = 0; /* requalify immediately after restoring visibility */
        return;
    }
    if(now >= a->next_scan) scan(a, now);
    a->foreground = owner;
    monitor_update(a, now);
    a->held = false;
    for(unsigned i = 0; i < a->count; i++) {
        activity_source_t * s = &a->devices[i];
        if(!drain(s, a, now)) {
            a->reliable = a->safe = false;
            a->next_scan          = 0;
            a->last               = now;
            break;
        }
        a->held |= s->held || s->dropped;
    }
}

/* The launcher may have handed control to an old app or the UART
 * device may have been replaced since libinput opened it. Never blank
 * unless the lease holder actually has the same navigation nodes open. */
static bool foreground_connected(const activity_t * a)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/fd", a->foreground);
    DIR * dir = opendir(path);
    if(!dir) return false;
    struct stat devices[MAX_INPUTS];
    unsigned missing = 0;
    for(unsigned i = 0; i < a->count; i++) {
        if(!a->devices[i].navigation) continue;
        if(fstat(a->devices[i].fd, &devices[i])) {
            closedir(dir);
            return false;
        }
        missing |= 1u << i;
    }
    struct dirent * entry;
    while(missing && (entry = readdir(dir))) {
        struct stat st;
        if(entry->d_name[0] == '.' || fstatat(dirfd(dir), entry->d_name, &st, 0) || !S_ISCHR(st.st_mode)) continue;
        for(unsigned i = 0; i < a->count; i++)
            if((missing & (1u << i)) && devices[i].st_dev == st.st_dev && devices[i].st_ino == st.st_ino)
                missing &= ~(1u << i);
    }
    closedir(dir);
    return missing == 0;
}

bool activity_shield(activity_t * a, int64_t now)
{
    if(a->shielded) return a->safe && !a->waking;
    int owner = a->foreground;
    if(!a->safe || a->held || owner <= 0 || !foreground_connected(a) || !pgs_wake_begin(a->gate)) {
        a->last = now;
        return false;
    }
    a->shielded    = true;
    int64_t before = a->last;
    /* A key can race the deadline. Recheck pressed state and queued
     * events after installing the filter, before ever writing zero. */
    for(unsigned i = 0; i < a->count; i++) {
        activity_source_t * s = &a->devices[i];
        if(!sync_keys(s) || s->held) {
            a->last = now;
            activity_release(a);
            return false;
        }
    }
    activity_update(a, now);
    if(!a->safe || a->held || a->waking || a->last != before || a->foreground != owner) {
        a->waking = true;
        return false;
    }
    return true;
}
#endif

void activity_init(activity_t * a)
{
    *a = (activity_t){.changes = -1, .gate = -1, .monitor = -1, .last = display_time()};
#ifndef SETTINGS_TEST
    a->gate = pgs_wake_open();
#endif
    activity_update(a, a->last);
}

void activity_close(activity_t * a)
{
    activity_release(a);
    monitor_close(a);
    for(unsigned i = 0; i < a->count; i++)
        if(a->devices[i].fd >= 0) close(a->devices[i].fd);
    if(a->changes >= 0) close(a->changes);
    if(a->gate >= 0) close(a->gate);
    *a = (activity_t){.changes = -1, .gate = -1, .monitor = -1};
}
