#include "backend/device/bluez.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* HIDP and BlueZ UHID export the local address as phys, the remote one
 * as uniq. Read attributes under one pinned sysfs directory. Never open
 * an input stream, consume a key or identify hardware by its display name. */
static bool attribute(int dir, const char * name, char * value, size_t size)
{
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0) return false;
    ssize_t n = read(fd, value, size - 1);
    close(fd);
    if(n <= 0 || (size_t)n >= size - 1) return false;
    value[n] = 0;
    g_strchomp(value);
    return true;
}

/* Linux input bitmaps list native words most significant first. */
static bool capability(const char * bitmap, unsigned code)
{
    unsigned bits    = sizeof(unsigned long) * CHAR_BIT;
    unsigned word    = code / bits;
    const char * end = bitmap + strlen(bitmap);
    for(;;) {
        const char * start = end;
        while(start > bitmap && g_ascii_isxdigit(start[-1])) start--;
        if(start == end || (start != bitmap && start[-1] != ' ')) return false;
        if(!word) {
            errno               = 0;
            unsigned long value = strtoul(start, NULL, 16);
            return !errno && (value & (1UL << (code % bits)));
        }
        if(start == bitmap) return false;
        end = start - 1;
        word--;
    }
}

static const char * match(int dir, const char * adapter, const bluez_peer_t * peer)
{
    char value[512];
    if(!attribute(dir, "id/bustype", value, sizeof(value)) || strcmp(value, "0005") ||
       !attribute(dir, "phys", value, sizeof(value)) || g_ascii_strcasecmp(value, adapter) ||
       !attribute(dir, "uniq", value, sizeof(value)) || g_ascii_strcasecmp(value, peer->address) ||
       !attribute(dir, "capabilities/ev", value, sizeof(value)) || !capability(value, EV_KEY))
        return NULL;
    bool relative = capability(value, EV_REL);
    if(!attribute(dir, "capabilities/key", value, sizeof(value))) return NULL;
    if(peer->type != BT_MOUSE && capability(value, KEY_A) && capability(value, KEY_ENTER)) return "HID · 已识别键盘";
    if(peer->type != BT_KEYBOARD && relative && capability(value, BTN_LEFT) &&
       attribute(dir, "capabilities/rel", value, sizeof(value)) && capability(value, REL_X) && capability(value, REL_Y))
        return "HID · 已识别鼠标";
    return NULL;
}

const char * bluez_input_status(const char * adapter, const bluez_peer_t * peer)
{
#ifdef PGS_BT_FIXTURE
    const char * root = g_getenv("PGS_BT_INPUT_FIXTURE");
#else
    const char * root = "/sys/class/input";
#endif
    g_autoptr(GDir) devices = root ? g_dir_open(root, 0, NULL) : NULL;
    const char * name;
    while(devices && (name = g_dir_read_name(devices))) {
        if(!g_str_has_prefix(name, "event") || !name[5] || name[5 + strspn(name + 5, "0123456789")]) continue;
        g_autofree char * path = g_build_filename(root, name, "device", NULL);
        int dir                = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if(dir < 0) continue;
        const char * result = match(dir, adapter, peer);
        close(dir);
        if(result) return result;
    }
    return "HID · 输入未确认";
}
