#include "uart_hid.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Follow kernel-owned sysfs links, never open the tty, event or hidraw devices.
 * sysfs attributes have synthetic sizes; read the returned bytes, not st_size. */
static DIR * directory(int parent, const char * name)
{
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(fd < 0) return NULL;
    DIR * dir = fdopendir(fd);
    if(!dir) close(fd);
    return dir;
}

static ssize_t attribute(int parent, const char * name, void * buf, size_t size)
{
    int fd = openat(parent, name, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if(fd < 0) return -errno;
    ssize_t n;
    do {
        n = read(fd, buf, size);
    } while(n < 0 && errno == EINTR);
    if(n < 0) n = -errno;
    close(fd);
    return n;
}

static bool is_keyboard_port(int port)
{
    char list[256];
    ssize_t n = attribute(port, "of_node/compatible", list, sizeof(list));
    if(n <= 0 || n == sizeof(list) || list[n - 1]) return false;
    /* DT compatible is a list of NUL-terminated strings, not a substring. */
    for(const char * s = list; s < list + n; s += strlen(s) + 1)
        if(!strcmp(s, "pgs,hid-over-uart")) return true;
    return false;
}

static uint32_t port_speed(int port)
{
    /* uart-hid-of reads this big-endian cell. The core checks the selected
     * speed before registering a BUS_RS232 HID child. */
    uint8_t b[5];
    ssize_t n = attribute(port, "of_node/baudrate", b, sizeof(b));
    if(n == -ENOENT) return 115200; /* Driver default only on a matching port. */
    if(n != 4) return 0;
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

/* serialN-M is a serdev name, not the board's UART index. Match the DT
 * alias to the parent of the keyboard node, not to the debug console. */
static void uart_alias(int root, int port, char name[16])
{
    struct stat parent;
    if(fstatat(port, "of_node/..", &parent, 0)) return;
    int base = openat(root, "firmware/devicetree/base", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(base < 0) return;
    DIR * aliases = directory(base, "aliases");
    if(aliases) {
        struct dirent * e;
        while((e = readdir(aliases))) {
            const char * alias = e->d_name;
            if(strncmp(alias, "serial", 6) || !alias[6] || strlen(alias) > 10 ||
               alias[6 + strspn(alias + 6, "0123456789")])
                continue;
            char path[256];
            ssize_t n = attribute(dirfd(aliases), alias, path, sizeof(path));
            if(n < 3 || path[0] != '/' || path[n - 1]) continue;
            struct stat target;
            if(!fstatat(base, path + 1, &target, 0) && target.st_dev == parent.st_dev &&
               target.st_ino == parent.st_ino) {
                snprintf(name, 16, "UART%.4s", alias + 6);
                break;
            }
        }
        closedir(aliases);
    }
    close(base);
}

static bool number(int port, const char * path, uint64_t * value)
{
    char buf[32];
    ssize_t n = attribute(port, path, buf, sizeof(buf));
    if(n <= 0 || n == sizeof(buf) || memchr(buf, 0, n)) return false;
    if(buf[n - 1] == '\n') n--;
    buf[n] = 0;
    if(!n || buf[0] < '0' || buf[0] > '9') return false;
    char * end;
    errno           = 0;
    uint64_t parsed = strtoull(buf, &end, !strncmp(buf, "0x", 2) ? 16 : 10);
    if(errno || end != buf + n) return false;
    *value = parsed;
    return true;
}

static void diagnostics(keyboard_info_t * info, int port)
{
    static const char * const counters[KBD_COUNTERS] = {"uart_hid/errors", "uart_hid/timeouts",
                                                        "uart_hid/reenumerations"};
    for(int i = 0; i < KBD_COUNTERS; i++) info->count_valid[i] = number(port, counters[i], &info->counts[i]);
    uint64_t v;
    if(number(port, "uart_hid/hid_version", &v) && v <= UINT16_MAX) info->hid_version = v;
    if(number(port, "uart_hid/escreen_version", &v) && v <= UINT16_MAX) {
        info->escreen_version     = v;
        info->has_escreen_version = true;
    }
    /* A numbered report may be larger than the transport will accept. */
    const char * sizes[] = {"uart_hid/input_max", "uart_hid/output_max"};
    for(int dir = 0; dir < KBD_DIRECTIONS; dir++) {
        if(!number(port, sizes[dir], &v) || v > UINT16_MAX) continue;
        if(!info->reports.known || v < info->reports.bytes[dir]) info->reports.bytes[dir] = v;
    }
}

/* input/inputN and hidraw/hidrawN are assigned dynamically. Only look
 * below the matching HID parent, never at a global device number. */
static bool child_node(int hid, const char * prefix, char * name, size_t size)
{
    DIR * dir = directory(hid, prefix);
    if(!dir) return false;
    size_t len = strlen(prefix);
    struct dirent * entry;
    bool found = false;
    while((entry = readdir(dir))) {
        const char * s = entry->d_name;
        if(strncmp(s, prefix, len) || !s[len] || s[len + strspn(s + len, "0123456789")] || strlen(s) >= size) continue;
        strcpy(name, s);
        found = true;
        break;
    }
    closedir(dir);
    return found;
}

static bool read_version(int hid, uint16_t * version)
{
    char input[24], path[48], text[8] = {0};
    if(!child_node(hid, "input", input, sizeof(input))) return false;
    snprintf(path, sizeof(path), "input/%s/id/version", input);
    ssize_t n = attribute(hid, path, text, sizeof(text));
    if(n == 5 && text[4] == '\n') text[--n] = 0;
    if(n != 4 || strspn(text, "0123456789abcdefABCDEF") != 4) return false;
    *version = strtoul(text, NULL, 16);
    return true;
}

static bool read_hid(keyboard_info_t * info, int hid)
{
    char event[1024];
    ssize_t n = attribute(hid, "uevent", event, sizeof(event));
    if(n <= 0 || n == sizeof(event) || memchr(event, 0, n)) return false;
    event[n]          = 0;
    const char * id   = NULL;
    const char * name = NULL;
    char * save;
    for(char * s = strtok_r(event, "\n", &save); s; s = strtok_r(NULL, "\n", &save)) {
        if(!strncmp(s, "HID_ID=", 7)) id = s + 7;
        if(!strncmp(s, "HID_NAME=", 9)) name = s + 9;
    }
    unsigned bus, vendor, product;
    char extra;
    if(!id || strlen(id) != 22 || strspn(id, "0123456789abcdefABCDEF:") != 22 ||
       sscanf(id, "%4x:%8x:%8x%c", &bus, &vendor, &product, &extra) != 3 || bus != BUS_RS232 || vendor > UINT16_MAX ||
       product > UINT16_MAX)
        return false;
    info->state   = KBD_ENUMERATED;
    info->vendor  = vendor;
    info->product = product;
    if(name && strlen(name) < sizeof(info->name)) strcpy(info->name, name);
    info->has_version = read_version(hid, &info->version);
    child_node(hid, "hidraw", info->hidraw, sizeof(info->hidraw));
    uint8_t * descriptor = malloc(4097);
    if(descriptor) {
        ssize_t size = attribute(hid, "report_descriptor", descriptor, 4097);
        if(size > 0) uart_hid_reports(&info->reports, descriptor, size);
        free(descriptor);
    }
    return true;
}

static void read_port(keyboard_info_t * info, DIR * port)
{
    info->state    = KBD_NOT_ENUMERATED;
    info->baudrate = port_speed(dirfd(port));
    struct dirent * entry;
    while((entry = readdir(port))) {
        if(strncmp(entry->d_name, "0013:", 5) || strlen(entry->d_name) >= sizeof(info->instance)) continue;
        int hid = openat(dirfd(port), entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if(hid < 0) continue;
        bool found = read_hid(info, hid);
        close(hid);
        if(found) {
            strcpy(info->instance, entry->d_name);
            diagnostics(info, dirfd(port));
            return;
        }
    }
}

void uart_hid_read(keyboard_info_t * info, const char * sysfs)
{
    *info    = (keyboard_info_t){0};
    int root = open(sysfs, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(root < 0) return;
    DIR * devices = directory(root, "bus/serial/devices");
    if(!devices) {
        close(root);
        return;
    }
    info->state = KBD_NO_INTERFACE;
    struct dirent * entry;
    while((entry = readdir(devices))) {
        const char * name = entry->d_name;
        if(strncmp(name, "serial", 6) || !strchr(name, '-') || strlen(name) >= sizeof(info->port)) continue;
        DIR * port = directory(dirfd(devices), name);
        if(!port) continue;
        if(is_keyboard_port(dirfd(port))) {
            keyboard_info_t next = {0};
            strcpy(next.port, name);
            uart_alias(root, dirfd(port), next.uart);
            read_port(&next, port);
            if(next.state == KBD_ENUMERATED || info->state == KBD_NO_INTERFACE) *info = next;
        }
        closedir(port);
        if(info->state == KBD_ENUMERATED) break;
    }
    closedir(devices);
    close(root);
}

void platform_read_keyboard(keyboard_info_t * info)
{
#if defined(PGS_SETTING_TESTS_ONLY)
    /* Headless tests use explicit snapshots or call uart_hid_read on a fixture. */
    *info = (keyboard_info_t){0};
#elif defined(PC_SIM) && PC_SIM
    const char * sysfs = getenv("PGS_SIM_UART_HID_SYSFS");
    if(sysfs && *sysfs) {
        uart_hid_read(info, sysfs);
        return;
    }
    *info = (keyboard_info_t){.state               = KBD_ENUMERATED,
                              .simulated           = true,
                              .baudrate            = 1000000,
                              .vendor              = 0x1209,
                              .product             = 0xe191,
                              .version             = 0x0100,
                              .has_version         = true,
                              .hid_version         = 0x0100,
                              .has_escreen_version = true,
                              .escreen_version     = 0x0001,
                              .uart                = "UART3",
                              .reports             = {.known     = true,
                                                      .bytes     = {32, 32},
                                                      .numbered  = {true, true},
                                                      .supported = {true, true, true, true, true, false, true, true}},
                              .counts              = {2, 1, 1},
                              .count_valid         = {true, true, true},
                              .name                = "EScreen Keyboard",
                              .port                = "serial0-0",
                              .hidraw              = "hidraw0"};
#else
    uart_hid_read(info, "/sys");
    uart_hid_probe_version(info);
#endif
}
