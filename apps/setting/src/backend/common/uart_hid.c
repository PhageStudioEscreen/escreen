#define _FILE_OFFSET_BITS 64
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
static bool child_node(int hid, const char * prefix, char * name, size_t size, bool * ambiguous)
{
    DIR * dir = directory(hid, prefix);
    if(!dir) return false;
    size_t len = strlen(prefix);
    struct dirent * entry;
    bool found = false;
    for(;;) {
        errno = 0;
        entry = readdir(dir);
        if(!entry) {
            if(errno) {
                found   = false;
                name[0] = 0;
            }
            break;
        }
        const char * s = entry->d_name;
        if(strncmp(s, prefix, len) || !s[len] || s[len + strspn(s + len, "0123456789")] || strlen(s) >= size) continue;
        if(found) {
            if(ambiguous) *ambiguous = true;
            name[0] = 0;
            closedir(dir);
            return false;
        }
        strcpy(name, s);
        found = true;
        if(!strcmp(prefix, "input")) break;
    }
    closedir(dir);
    return found;
}

static bool read_version(int hid, uint16_t * version)
{
    char input[24], path[48], text[8] = {0};
    if(!child_node(hid, "input", input, sizeof(input), NULL)) return false;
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
    info->vendor  = vendor;
    info->product = product;
    if(name && strlen(name) < sizeof(info->name)) strcpy(info->name, name);
    info->has_version = read_version(hid, &info->version);
    struct stat st;
    if(fstat(hid, &st)) return false;
    info->hid_inode = st.st_ino;
    bool multiple   = false;
    if(child_node(hid, "hidraw", info->hidraw, sizeof(info->hidraw), &multiple)) {
        char path[48];
        snprintf(path, sizeof(path), "hidraw/%s", info->hidraw);
        if(!fstatat(hid, path, &st, 0))
            info->raw_inode = st.st_ino;
        else
            info->hidraw[0] = 0;
    }
    if(multiple) {
        *info = (keyboard_info_t){.state = KBD_AMBIGUOUS};
        return true;
    }
    uint8_t * descriptor = malloc(4097);
    if(descriptor) {
        ssize_t size = attribute(hid, "report_descriptor", descriptor, 4097);
        if(size > 0 && uart_hid_reports(&info->reports, descriptor, size)) {
            for(ssize_t i = 0; i < size; i++) info->descriptor_tag = info->descriptor_tag * 33u + descriptor[i];
        }
        free(descriptor);
    }
    return true;
}

static void read_port(keyboard_info_t * info, DIR * port)
{
    info->state    = KBD_NOT_ENUMERATED;
    info->baudrate = port_speed(dirfd(port));
    struct dirent * entry;
    bool found = false;
    for(;;) {
        errno = 0;
        entry = readdir(port);
        if(!entry) {
            if(errno) *info = (keyboard_info_t){.state = KBD_UNAVAILABLE};
            break;
        }
        const char * name = entry->d_name;
        if(strncmp(name, "0013:", 5)) continue;
        if(found) {
            *info = (keyboard_info_t){.state = KBD_AMBIGUOUS};
            return;
        }
        found = true;
        if(strlen(name) < 19 || strlen(name) >= sizeof(info->instance) ||
           name[15 + strspn(name + 15, "0123456789abcdefABCDEF")])
            continue;
        int hid = openat(dirfd(port), name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if(hid < 0) continue;
        keyboard_info_t next = *info;
        bool ok              = read_hid(&next, hid);
        close(hid);
        if(!ok) continue;
        if(next.state == KBD_AMBIGUOUS) {
            *info = next;
            return;
        }
        char prefix[16];
        snprintf(prefix, sizeof(prefix), "0013:%04X:%04X.", next.vendor, next.product);
        if(strncasecmp(name, prefix, 15)) continue;
        next.state = KBD_ENUMERATED;
        strcpy(next.instance, name);
        diagnostics(&next, dirfd(port));
        *info = next;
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
    for(;;) {
        errno = 0;
        entry = readdir(devices);
        if(!entry) {
            if(errno) *info = (keyboard_info_t){.state = KBD_UNAVAILABLE};
            break;
        }
        const char * name = entry->d_name;
        if(strncmp(name, "serial", 6) || strlen(name) >= sizeof(info->port)) continue;
        const char * dash = name + 6 + strspn(name + 6, "0123456789");
        if(dash == name + 6 || *dash != '-' || !dash[1] || dash[1 + strspn(dash + 1, "0123456789")]) continue;
        DIR * port = directory(dirfd(devices), name);
        if(!port) {
            *info = (keyboard_info_t){.state = KBD_UNAVAILABLE};
            break;
        }
        if(is_keyboard_port(dirfd(port))) {
            if(info->state != KBD_NO_INTERFACE) {
                *info = (keyboard_info_t){.state = KBD_AMBIGUOUS};
                closedir(port);
                break;
            }
            strcpy(info->port, name);
            uart_alias(root, dirfd(port), info->uart);
            read_port(info, port);
        }
        closedir(port);
    }
    closedir(devices);
    close(root);
}

bool uart_hid_same(const keyboard_info_t * a, const keyboard_info_t * b)
{
    return a->state == b->state && a->vendor == b->vendor && a->product == b->product && a->hid_inode == b->hid_inode &&
           a->raw_inode == b->raw_inode && a->descriptor_tag == b->descriptor_tag &&
           a->reports.query_v1 == b->reports.query_v1 &&
           !memcmp(a->reports.bytes, b->reports.bytes, sizeof(a->reports.bytes)) && !strcmp(a->port, b->port) &&
           !strcmp(a->instance, b->instance) && !strcmp(a->hidraw, b->hidraw);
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
#endif
}
