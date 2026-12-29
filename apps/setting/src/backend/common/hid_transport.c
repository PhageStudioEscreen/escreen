#define _FILE_OFFSET_BITS 64
#define _GNU_SOURCE
#include "uart_hid.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>
#include <linux/hidraw.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(SETTINGS_TEST) && !defined(PGS_SETTING_TESTS_ONLY) && (!defined(PC_SIM) || !PC_SIM)
static bool verified(int fd, const keyboard_info_t * info, bool writer)
{
    struct stat file, parent, selected, raw;
    struct hidraw_devinfo id;
    char path[128], phys[64] = {0};
    if(fstat(fd, &file) || !S_ISCHR(file.st_mode) || ioctl(fd, HIDIOCGRAWINFO, &id) < 0 || id.bustype != BUS_RS232 ||
       (uint16_t)id.vendor != info->vendor || (uint16_t)id.product != info->product ||
       ioctl(fd, HIDIOCGRAWPHYS(sizeof(phys) - 1), phys) < 0 || strcmp(phys, info->port))
        return false;
    snprintf(path, sizeof(path), "/sys/dev/char/%u:%u", major(file.st_rdev), minor(file.st_rdev));
    if(stat(path, &raw) || raw.st_ino != info->raw_inode) return false;
    strcat(path, "/device");
    if(stat(path, &parent) || parent.st_ino != info->hid_inode) return false;
    snprintf(path, sizeof(path), "/sys/bus/serial/devices/%s/%s", info->port, info->instance);
    if(stat(path, &selected) || selected.st_dev != parent.st_dev || selected.st_ino != parent.st_ino) return false;
    /* Keep the 4K ioctl buffer off the application thread stack. */
    struct hidraw_report_descriptor * desc = calloc(1, sizeof(*desc));
    if(!desc) return false;
    keyboard_reports_t reports;
    bool valid = ioctl(fd, HIDIOCGRDESCSIZE, &desc->size) >= 0 && desc->size && desc->size <= sizeof(desc->value) &&
                 ioctl(fd, HIDIOCGRDESC, desc) >= 0 && uart_hid_reports(&reports, desc->value, desc->size) &&
                 (reports.query_v1 || (!writer && reports.monitor_input));
    uint32_t tag = 0;
    if(valid)
        for(unsigned i = 0; i < desc->size; i++) tag = tag * 33u + desc->value[i];
    free(desc);
    return valid && tag == info->descriptor_tag;
}
#endif

int uart_hid_open(const keyboard_info_t * info, bool writer)
{
#if defined(SETTINGS_TEST) || defined(PGS_SETTING_TESTS_ONLY) || (defined(PC_SIM) && PC_SIM)
    (void)info;
    (void)writer;
    errno = ENODEV;
    return -1;
#else
    if(info->state != KBD_ENUMERATED || !info->hidraw[0] || !info->raw_inode ||
       (writer && (!info->reports.query_v1 || info->reports.bytes[KBD_RX] < ESCREEN_STATE_SIZE ||
                   info->reports.bytes[KBD_TX] < 2))) {
        errno = ENODEV;
        return -1;
    }
    char path[48];
    snprintf(path, sizeof(path), "/dev/%s", info->hidraw);
    int fd = open(path, (writer ? O_RDWR : O_RDONLY) | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if(fd >= 0 && !verified(fd, info, writer)) {
        close(fd);
        errno = ENODEV;
        return -1;
    }
    return fd;
#endif
}
