#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "panel.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <linux/magic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#define CLASS "sys/class/backlight"
#define TREE "sys/firmware/devicetree/base"
#define PANEL TREE "/dsi@ff640000/panel@0"
#define PWM TREE "/backlight"

static bool integer(const cJSON * item, unsigned min, unsigned max, unsigned * out)
{
    if(!cJSON_IsNumber(item) || !(item->valuedouble >= min && item->valuedouble <= max) ||
       item->valuedouble != (unsigned)item->valuedouble)
        return false;
    *out = (unsigned)item->valuedouble;
    return true;
}

static bool is_string(const cJSON * item, const char * s)
{
    return cJSON_IsString(item) && !strcmp(item->valuestring, s);
}

panel_rule_t panel_rule(const cJSON * root, const char * model)
{
    panel_rule_t none = {0}, r = {0};
    const cJSON * display  = cJSON_GetObjectItemCaseSensitive(root, "display");
    const cJSON * profiles = cJSON_GetObjectItemCaseSensitive(display, "profiles");
    unsigned version;
    if(!cJSON_IsObject(display) || !integer(cJSON_GetObjectItemCaseSensitive(display, "version"), 1, 1, &version) ||
       !cJSON_IsArray(profiles) || !model)
        return none;
    const cJSON * profile;
    cJSON_ArrayForEach(profile, profiles)
    {
        if(!cJSON_IsObject(profile)) return none;
        const cJSON * name = cJSON_GetObjectItemCaseSensitive(profile, "model");
        if(!cJSON_IsString(name) || !*name->valuestring) return none;
        if(!is_string(name, model)) continue;
        if(r.kind) return none;
        const cJSON * driver = cJSON_GetObjectItemCaseSensitive(profile, "driver");
        /* The firmware may restrict these two routes, never exchange them. */
        if(!strcmp(model, "PhageStudio EScreen 1.91") && is_string(driver, "dcs"))
            r.kind = PANEL_DCS;
        else if(!strcmp(model, "PhageStudio EScreen 2.29") && is_string(driver, "pwm"))
            r.kind = PANEL_PWM;
        else
            return none;
        const cJSON * readback = cJSON_GetObjectItemCaseSensitive(profile, "readback");
        if(is_string(readback, "cached"))
            r.readback = READ_CACHE;
        else if(r.kind == PANEL_DCS && is_string(readback, "hardware"))
            r.readback = READ_HARDWARE;
        else if(!is_string(readback, "none"))
            return none;
        const cJSON * dim = cJSON_GetObjectItemCaseSensitive(profile, "allow_dim");
        const cJSON * off = cJSON_GetObjectItemCaseSensitive(profile, "allow_off");
        unsigned max      = r.kind == PANEL_DCS ? 255 : 8;
        if(!integer(cJSON_GetObjectItemCaseSensitive(profile, "max_raw"), max, max, &r.max) ||
           !integer(cJSON_GetObjectItemCaseSensitive(profile, "min_visible_raw"), 1, max, &r.min) ||
           !integer(cJSON_GetObjectItemCaseSensitive(profile, "rescue_raw"), r.min, max, &r.rescue) ||
           !cJSON_IsBool(dim) || !cJSON_IsBool(off))
            return none;
        r.dim = cJSON_IsTrue(dim);
        r.off = cJSON_IsTrue(off);
    }
    return r;
}

uint32_t panel_map(panel_rule_t rule, unsigned percent)
{
    uint64_t raw = ((uint64_t)percent * rule.max + 50) / 100;
    return raw < rule.min ? rule.min : raw > rule.max ? rule.max : (uint32_t)raw;
}

void panel_close(panel_t * p)
{
    if(p->dir >= 0) close(p->dir);
    p->dir = -1;
}

bool panel_same(const panel_t * a, const panel_t * b)
{
    return a->dir >= 0 && b->dir >= 0 && a->device == b->device && a->inode == b->inode;
}

static ssize_t attribute(int dir, const char * name, void * buf, size_t capacity)
{
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if(fd < 0) return -1;
    struct stat st;
    ssize_t count = -1;
    if(!fstat(fd, &st) && S_ISREG(st.st_mode)) {
        do count = read(fd, buf, capacity);
        while(count < 0 && errno == EINTR);
    }
    close(fd);
    return count;
}

static bool numeric(int dir, const char * name, unsigned * value)
{
    char s[16];
    ssize_t n = attribute(dir, name, s, sizeof(s));
    if(n <= 0 || n == (ssize_t)sizeof(s)) return false;
    if(s[n - 1] == '\n') n--;
    if(!n) return false;
    uint64_t v = 0;
    for(ssize_t i = 0; i < n; i++) {
        if(s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + s[i] - '0';
        if(v > UINT32_MAX) return false;
    }
    *value = (unsigned)v;
    return true;
}

bool panel_cached(const panel_t * panel, unsigned * value)
{
    return numeric(panel->dir, "brightness", value);
}

/* Sysfs class and of_node entries are symlinks. Resolve only within the
 * correct device subtree, then pin the directory and use fixed leaves. */
static bool under(const char * path, const char * base)
{
    size_t n = strlen(base);
    return !strncmp(path, base, n) && path[n] == '/';
}

/* Both supported DTBs use a single NUL-terminated compatible string. */
static bool compatible(const char * name, const char * expected)
{
    char buf[64];
    size_t n = strlen(expected) + 1;
    return n < sizeof(buf) && attribute(AT_FDCWD, name, buf, sizeof(buf)) == (ssize_t)n && !memcmp(buf, expected, n);
}

static bool route(const char * path, panel_kind_t kind)
{
    g_autofree char * of       = g_build_filename(path, "device/of_node", NULL);
    g_autofree char * node     = realpath(of, NULL);
    g_autofree char * expected = realpath(kind == PANEL_DCS ? PANEL : PWM, NULL);
    g_autofree char * tree     = realpath(TREE, NULL);
    if(!node || !tree || !expected || !under(node, tree) || strcmp(node, expected)) return false;
    /* Stock 1.91 registers the panel itself. Stock 2.29 references a
     * separate PWM backlight; neither may fall back to the other route. */
    if(!compatible(PANEL "/compatible", "simple-panel-dsi")) return false;
    struct stat st;
    if(kind == PANEL_DCS) return lstat(PANEL "/backlight", &st) < 0 && errno == ENOENT;
    if(!compatible(PWM "/compatible", "pwm-backlight")) return false;
    unsigned char ref[5], phandle[5];
    ssize_t len = attribute(AT_FDCWD, PANEL "/backlight", ref, sizeof(ref));
    return len == 4 && memcmp(ref, "\0\0\0\0", 4) && memcmp(ref, "\xff\xff\xff\xff", 4) &&
           attribute(AT_FDCWD, PWM "/phandle", phandle, sizeof(phandle)) == 4 && !memcmp(ref, phandle, 4);
}

const char * panel_find(panel_t * panel, panel_rule_t rule)
{
    *panel = (panel_t){.dir = -1};
    if(!rule.kind) return "UnsupportedPanel";
    g_autofree char * base = realpath("sys/devices", NULL);
    g_autofree char * root = getcwd(NULL, 0);
    if(!base || !root) return "NoDevice";
    g_autofree char * expected_base = g_build_filename(root, "sys/devices", NULL);
    if(strcmp(base, expected_base)) return "InvalidDevice";
    DIR * dir = opendir(CLASS);
    if(!dir) return "NoDevice";
    const char * reason = "NoDevice";
    struct dirent * entry;
    unsigned matches = 0;
    for(;;) {
        errno = 0;
        entry = readdir(dir);
        if(!entry) {
            if(errno) reason = "InvalidDevice"; /* Uniqueness not established. */
            break;
        }
        if(entry->d_name[0] == '.') continue;
        g_autofree char * name = g_build_filename(CLASS, entry->d_name, NULL);
        g_autofree char * path = realpath(name, NULL);
        if(!path || !under(path, base) || !route(path, rule.kind)) continue;
        if(++matches > 1) {
            reason = "AmbiguousDevice";
            break;
        }
        panel->dir = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        struct stat st;
        reason = "InvalidDevice";
        if(panel->dir < 0 || fstat(panel->dir, &st)) continue;
#ifndef SETTINGS_TEST
        struct statfs fs;
        if(fstatfs(panel->dir, &fs) || fs.f_type != SYSFS_MAGIC || st.st_uid != 0) continue;
#endif
        panel->device = st.st_dev;
        panel->inode  = st.st_ino;
        unsigned max, current, power;
        char type[8];
        if(attribute(panel->dir, "type", type, sizeof(type)) != 4 || memcmp(type, "raw\n", 4)) continue;
        if(!numeric(panel->dir, "max_brightness", &max) || max != rule.max) {
            reason = "InvalidRange";
            continue;
        }
        if(!panel_cached(panel, &current) || current > max) continue;
        if(faccessat(panel->dir, "brightness", W_OK, 0)) {
            reason = "AccessDenied";
            continue;
        }
        if(!numeric(panel->dir, "bl_power", &power) || power != 0) {
            reason = "NotPrepared";
            continue;
        }
        reason = NULL;
    }
    closedir(dir);
    if(reason) panel_close(panel);
    return reason;
}

const char * panel_write(panel_t * panel, panel_rule_t rule, unsigned raw, pgs_display_t * out)
{
    out->has_observation = false;
    out->observed_raw    = 0;
    if(raw > rule.max || (raw && raw < rule.min) || (!raw && !rule.off)) return "InvalidRange";
    panel_t check;
    const char * error = panel_find(&check, rule);
    if(error) return error;
    bool same = panel_same(&check, panel);
    panel_close(&check);
    if(!same) return "DeviceChanged";
    char text[24];
    int n     = snprintf(text, sizeof(text), "%u\n", raw);
    int flags = O_WRONLY | O_NOFOLLOW | O_CLOEXEC;
#ifdef SETTINGS_TEST
    if(!access("panel-fail", F_OK)) return "WriteError";
    if(!access("panel-short", F_OK)) return "ShortWrite";
    flags |= O_TRUNC;
#endif
    int fd = openat(panel->dir, "brightness", flags);
    if(fd < 0) return "WriteError";
    ssize_t rc;
    do rc = write(fd, text, n);
    while(rc < 0 && errno == EINTR);
    if(close(fd) || rc < 0) return "WriteError";
    if(rc != n) return "ShortWrite";
    /* Stock DCS get_brightness also returns zero before prepare. A
     * zero read cannot independently verify that the panel is dark. */
    if(rule.readback != READ_NONE && (raw || rule.readback != READ_HARDWARE)) {
        const char * attr = rule.readback == READ_HARDWARE ? "actual_brightness" : "brightness";
        unsigned observed;
        if(!numeric(panel->dir, attr, &observed) || observed > rule.max) return "ReadError";
        out->has_observation = true;
        out->observed_raw    = observed;
        if(observed != raw) return "ReadbackMismatch";
    }
    error = panel_find(&check, rule);
    if(error) return error;
    same = panel_same(&check, panel);
    panel_close(&check);
    return same ? NULL : "DeviceChanged";
}

/* Exclusive writer only, after stopping the display thread or reaping the
 * worker. A DRM handover can outlast one attempt. Revalidate the route
 * each time; never use a stale directory or fall back to a different panel. */
bool panel_restore(panel_rule_t rule, unsigned raw)
{
    if(!raw || raw < rule.min || raw > rule.max) return false;
    for(unsigned attempt = 0; attempt < 5; attempt++) {
        if(attempt) usleep(100000);
        panel_t panel;
        if(panel_find(&panel, rule)) continue;
        pgs_display_t state = {0};
        bool ok             = !panel_write(&panel, rule, raw, &state);
        panel_close(&panel);
        if(ok) return true;
    }
    return false;
}
