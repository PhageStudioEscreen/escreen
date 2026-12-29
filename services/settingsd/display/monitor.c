#define _GNU_SOURCE
#include "monitor.h"
#include "pgs_escreen_reports.h"
#include <errno.h>
#include <glib.h>
#include <string.h>
#include <unistd.h>

#ifdef SETTINGS_TEST
#include <sys/socket.h>
#include <sys/un.h>

/* One datagram per report, just like hidraw. Never open a real device
 * from the headless daemon, even when no fixture was supplied. */
static int open_monitor(const activity_t * input)
{
    (void)input;
    struct sockaddr_un addr = {.sun_family = AF_UNIX, .sun_path = "run/monitor.sock"};
    int fd                  = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(fd < 0) return -1;
    unlink(addr.sun_path); /* stale socket after the worker crash test */
    if(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) return fd;
    close(fd);
    return -1;
}
#else
#include "backend/common/uart_hid.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>

/* Only inspect hidraw children of the already authenticated UART keyboard.
 * Check the opened descriptor again: hidrawN can be reused during hotplug. */
static bool matches(int fd, const char * parent)
{
    struct stat st;
    struct hidraw_devinfo info;
    char path[96];
    if(fstat(fd, &st) || !S_ISCHR(st.st_mode) || ioctl(fd, HIDIOCGRAWINFO, &info) < 0 || info.bustype != BUS_RS232)
        return false;
    snprintf(path, sizeof(path), "sys/dev/char/%u:%u/device", major(st.st_rdev), minor(st.st_rdev));
    g_autofree char * hid = realpath(path, NULL);
    if(!hid || strcmp(hid, parent)) return false;
    struct hidraw_report_descriptor descriptor = {0};
    if(ioctl(fd, HIDIOCGRDESCSIZE, &descriptor.size) < 0 || !descriptor.size ||
       descriptor.size > sizeof(descriptor.value) || ioctl(fd, HIDIOCGRDESC, &descriptor) < 0)
        return false;
    keyboard_reports_t reports;
    return uart_hid_reports(&reports, descriptor.value, descriptor.size) && reports.monitor_input;
}

static int open_monitor(const activity_t * input)
{
    int keyboard = -1;
    for(unsigned i = 0; i < input->count; i++) {
        if(!input->devices[i].keyboard) continue;
        if(keyboard >= 0) return -1;
        keyboard = input->devices[i].fd;
    }
    struct stat st;
    if(keyboard < 0 || fstat(keyboard, &st)) return -1;
    char path[96];
    snprintf(path, sizeof(path), "sys/dev/char/%u:%u/device/device", major(st.st_rdev), minor(st.st_rdev));
    g_autofree char * parent = realpath(path, NULL);
    if(!parent) return -1;
    g_autofree char * children = g_build_filename(parent, "hidraw", NULL);
    DIR * dir                  = opendir(children);
    if(!dir) return -1;
    int result = -1;
    struct dirent * entry;
    while((entry = readdir(dir))) {
        const char * name = entry->d_name;
        if(strncmp(name, "hidraw", 6) || !name[6] || name[6 + strspn(name + 6, "0123456789")]) continue;
        g_autofree char * device = g_build_filename("/dev", name, NULL);
        int fd                   = open(device, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
        if(fd < 0) continue;
        if(matches(fd, parent)) {
            result = fd;
            break;
        }
        close(fd);
    }
    closedir(dir);
    return result;
}
#endif

void monitor_close(activity_t * a)
{
    if(a->monitor >= 0) {
        close(a->monitor);
#ifdef SETTINGS_TEST
        unlink("run/monitor.sock");
#endif
    }
    a->monitor       = -1;
    a->monitor_retry = 0;
}

void monitor_update(activity_t * a, int64_t now)
{
    if(a->monitor < 0) {
        if(now < a->monitor_retry) return;
        a->monitor = open_monitor(a);
        if(a->monitor < 0) {
            a->monitor_retry = now + G_USEC_PER_SEC;
            return;
        }
    }
    /* QMK sends eight bytes including ID, although the descriptor reserves
     * eight payload bytes. Leave room to reject overlong packets. Both
     * edges count; a route change can send the release elsewhere, so never
     * latch held state from these hints. No key data leaves this stack. */
    for(unsigned i = 0; i < 64; i++) {
        uint8_t report[10];
        ssize_t n = read(a->monitor, report, sizeof(report));
        if(n < 0 && errno == EINTR) continue;
        if(n < 0 && errno == EAGAIN) return;
        if(n <= 0) {
            monitor_close(a);
            a->monitor_retry = now + G_USEC_PER_SEC;
            return;
        }
        if((n == 8 || n == 9) && report[0] == ESCREEN_REPORT_ID_MONITOR_INPUT && report[7] <= 1)
            a->last = MAX(a->last, now);
    }
}
