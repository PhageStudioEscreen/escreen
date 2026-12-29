#include "uart_hid.h"

#if !defined(PC_SIM) || !PC_SIM
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* Only the matched EScreen collection accepts GET_VERSION. Use a private
 * hidraw queue, never the tty or evdev, and keep all I/O off the UI thread. */
static bool query(int fd, const keyboard_info_t * info, uint16_t * version)
{
    struct hidraw_devinfo raw;
    char phys[64] = {0};
    if(ioctl(fd, HIDIOCGRAWINFO, &raw) || raw.bustype != BUS_RS232 || (uint16_t)raw.vendor != info->vendor ||
       (uint16_t)raw.product != info->product || ioctl(fd, HIDIOCGRAWPHYS(sizeof(phys) - 1), phys) < 0 ||
       strcmp(phys, info->port))
        return false;
    const uint8_t request[] = {ESCREEN_OUT, ESCREEN_GET_VERSION};
    if(write(fd, request, sizeof(request)) != sizeof(request)) return false;
    struct pollfd p = {.fd = fd, .events = POLLIN};
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    for(;;) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        int64_t ms = (now.tv_sec - start.tv_sec) * 1000LL + (now.tv_nsec - start.tv_nsec) / 1000000;
        if(ms >= 350) return false;
        int ready = poll(&p, 1, 350 - ms);
        if(ready < 0 && errno == EINTR) continue;
        if(ready <= 0 || !(p.revents & POLLIN)) return false;
        uint8_t reply[4];
        ssize_t n = read(fd, reply, sizeof(reply));
        if(n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if(n <= 0) return false;
        if(n == sizeof(reply) && reply[0] == ESCREEN_IN && reply[1] == ESCREEN_GET_VERSION) {
            *version = reply[2] | ((uint16_t)reply[3] << 8);
            return true;
        }
    }
}

/* A HID instance changes on every enumeration. At most one outstanding
 * query, and no periodic requests when an older firmware does not answer. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static keyboard_info_t probe;
static bool running;

static void * worker(void * unused)
{
    (void)unused;
    char path[40];
    snprintf(path, sizeof(path), "/dev/%s", probe.hidraw);
    int fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    /* sysfs may be visible just before devtmpfs creates the character node. */
    bool retry_open  = fd < 0 && (errno == ENOENT || errno == ENODEV || errno == EINTR);
    uint16_t version = 0;
    bool valid       = fd >= 0 && query(fd, &probe, &version);
    if(fd >= 0) close(fd);
    pthread_mutex_lock(&lock);
    if(retry_open) probe.instance[0] = 0;
    probe.escreen_version     = version;
    probe.has_escreen_version = valid;
    running                   = false;
    pthread_mutex_unlock(&lock);
    return NULL;
}

void uart_hid_probe_version(keyboard_info_t * info)
{
    if(info->state != KBD_ENUMERATED || !info->reports.known || !info->reports.supported[KBD_ESCREEN] ||
       info->reports.bytes[KBD_TX] < 2 || info->reports.bytes[KBD_RX] < 4 || !info->hidraw[0] || !info->instance[0] ||
       info->has_escreen_version)
        return;
    pthread_mutex_lock(&lock);
    if(!running) {
        if(!strcmp(probe.instance, info->instance) && !strcmp(probe.port, info->port)) {
            info->has_escreen_version = probe.has_escreen_version;
            info->escreen_version     = probe.escreen_version;
        } else {
            pthread_t thread;
            probe = *info;
            if(!pthread_create(&thread, NULL, worker, NULL)) {
                running = true;
                pthread_detach(thread);
            } else {
                probe.instance[0] = 0;
            }
        }
    }
    pthread_mutex_unlock(&lock);
}
#endif
