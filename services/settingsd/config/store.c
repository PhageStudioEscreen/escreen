#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "store.h"
#include "core/battery_config.h"

#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define MAIN "settings.json"
#define BACKUP "settings.bak"
#define MARKER "initialized"
#define LIMIT 65536

/* All paths are relative to / in the daemon, or to a private fixture root
 * in the separately compiled test executable. */
#ifdef SETTINGS_TEST
static bool fault(const char * stage)
{
    char action[80] = {0};
    FILE * f        = fopen("fault", "r");
    if(!f) return false;
    bool match = fgets(action, sizeof(action), f) && !strcmp(action, stage);
    fclose(f);
    if(match && !access("crash", F_OK)) _exit(77);
    return match;
}
#else
#define fault(stage) false
#endif

static bool trusted(int fd, bool directory)
{
    struct stat st;
    return !fstat(fd, &st) && st.st_uid == geteuid() && !(st.st_mode & 0022) &&
           (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink == 1);
}

static uint64_t mount_id(int fd)
{
    struct statx st = {0};
    if(!statx(fd, "", AT_EMPTY_PATH, STATX_MNT_ID, &st) && (st.stx_mask & STATX_MNT_ID) && st.stx_mnt_id)
        return st.stx_mnt_id;
    /* Older statx implementations may omit this field. Never accept a
     * missing mount identifier as evidence that two paths share a mount. */
    char path[64], line[128];
    snprintf(path, sizeof(path), "/proc/self/fdinfo/%d", fd);
    FILE * f = fopen(path, "r");
    if(!f) return 0;
    unsigned long long id = 0;
    while(fgets(line, sizeof(line), f))
        if(sscanf(line, "mnt_id: %llu", &id) == 1) break;
    fclose(f);
    return id;
}

static bool same_mount(int parent, int child)
{
    uint64_t id = mount_id(parent);
    return id && id == mount_id(child);
}

static int directory(int parent, const char * name, bool create)
{
    int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    int fd    = openat(parent, name, flags);
    if(fd < 0 && errno == ENOENT && create) {
        if(mkdirat(parent, name, 0700) || fsync(parent)) return -1;
        fd = openat(parent, name, flags);
    }
    if(fd >= 0 && (!trusted(fd, true) || (parent != AT_FDCWD && !same_mount(parent, fd)))) {
        close(fd);
        errno = EPERM;
        return -1;
    }
    return fd;
}

#ifndef SETTINGS_TEST
static bool userdata_mount(uint64_t id)
{
    /* Both eMMC and TF images mount a whole ext4 volume here. Do not
     * accept a directory on rootfs, a bind of a subdirectory or tmpfs. */
    FILE * mounts = fopen("/proc/self/mountinfo", "r");
    if(!mounts) return false;
    bool ok     = false;
    char * line = NULL;
    size_t size = 0;
    while(getline(&line, &size, mounts) > 0) {
        unsigned long long current;
        int offset = 0;
        if(sscanf(line, "%llu %*u %*u:%*u %n", &current, &offset) == 1 && current == id) {
            ok = offset && g_str_has_prefix(line + offset, "/ /userdata ") && strstr(line, " - ext4 ");
            break;
        }
    }
    free(line);
    fclose(mounts);
    return ok;
}
#endif

static int userdata(uint64_t * mount, bool * ro)
{
    *mount = 0;
    *ro    = true;
    int fd = directory(AT_FDCWD, "userdata", false);
    if(fd < 0) return -1;
    struct statvfs fs;
    uint64_t id = mount_id(fd);
    bool valid  = id && !fstatvfs(fd, &fs);
#ifndef SETTINGS_TEST
    struct stat root, data;
    valid = valid && !stat("/", &root) && !fstat(fd, &data) && root.st_dev != data.st_dev && userdata_mount(id);
#endif
    if(!valid || fault("nomount")) {
        close(fd);
        return -1;
    }
    *mount = id;
    *ro    = (fs.f_flag & ST_RDONLY) || fault("readonly");
    return fd;
}

static int descend(int parent, const char * name, bool create)
{
    if(parent < 0) return -1;
    int fd    = directory(parent, name, create);
    int error = errno;
    close(parent);
    errno = error;
    return fd;
}

static int system_dir(int data, bool create)
{
    return descend(descend(data, "pgs", create), "system", create);
}

static bool same_directory(const store_t * s)
{
    uint64_t mount;
    bool ro;
    int fd = system_dir(userdata(&mount, &ro), false);
    if(fd < 0) return false;
    struct stat old, now;
    bool ok =
        mount == s->mount && ro == s->readonly && !fstat(fd, &now) && !fstat(s->dir, &old) && old.st_ino == now.st_ino;
    close(fd);
    return ok;
}

bool store_reload_needed(const store_t * s)
{
    if(s->state == UNCERTAIN || !strcmp(s->reason, "StorageChanged")) return true;
    if(s->dir >= 0) return !same_directory(s);
    uint64_t mount;
    bool ro;
    int fd = userdata(&mount, &ro);
    if(fd >= 0) close(fd);
    return mount != s->mount || ro != s->readonly;
}

static file_status_t read_file(int parent, const char * name, char ** out)
{
    *out = NULL;
    if(parent < 0) return errno == ENOENT ? MISSING : INACCESSIBLE;
    int fd = openat(parent, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if(fd < 0) return errno == ENOENT ? MISSING : INACCESSIBLE;
    file_status_t result = INACCESSIBLE;
    if(!trusted(fd, false) || !same_mount(parent, fd)) goto done;
    char * buf  = g_malloc(LIMIT + 1);
    size_t size = 0;
    while(size <= LIMIT) {
        ssize_t n = read(fd, buf + size, LIMIT + 1 - size);
        if(n < 0 && errno == EINTR) continue;
        if(n < 0) break;
        if(!n) {
            buf[size] = 0;
            if(!g_utf8_validate(buf, size, NULL))
                result = DAMAGED;
            else {
                *out   = buf;
                buf    = NULL;
                result = VALID;
            }
            break;
        }
        size += n;
    }
    if(size > LIMIT) result = DAMAGED;
    g_free(buf);
done:
    close(fd);
    return result;
}

static file_status_t read_config(int dir, const char * name, bool factory, preferences_t * out)
{
    char * text;
    file_status_t result = read_file(dir, name, &text);
    if(result == VALID) result = config_parse(text, factory, out);
    g_free(text);
    return result;
}

static int firmware(void)
{
    return descend(directory(AT_FDCWD, "etc", false), "pgs", false);
}

static void hardware(store_t * s, int dir)
{
    char model[128] = {0}, *text;
    FILE * f        = fopen("proc/device-tree/model", "rb");
    if(f) {
        if(fread(model, 1, sizeof(model), f) == sizeof(model) || ferror(f)) model[0] = 0;
        fclose(f);
        model[strcspn(model, "\r\n")] = 0;
    }
    if(read_file(dir, "hardware.json", &text) != VALID) return;
    cJSON * root = config_json(text);
    if(root) {
        s->internal = battery_internal_config(text, model);
        mic_filter_parse(&s->mic, text, model);
        cJSON_Delete(root);
    }
    g_free(text);
}

static bool legacy(store_t * s, preferences_t * p)
{
    uint64_t mount;
    bool ro;
    int data = userdata(&mount, &ro);
    if(data < 0 || mount != s->mount || ro) {
        if(data >= 0) close(data);
        return false;
    }
    int dir = descend(descend(descend(data, "pgs", false), "apps", false), "setting", false);
    char * text;
    file_status_t status = read_file(dir, "config.json", &text);
    if(dir >= 0) close(dir);
    if(status == DAMAGED || (status == VALID && !config_import(text, p))) s->reason = "InvalidLegacy";
    g_free(text);
    return status != INACCESSIBLE;
}

static bool prepare(const store_t * s, char tmp[64], const char * text)
{
    if(!text || !same_directory(s)) return false;
    g_autofree char * id = g_uuid_string_random();
    snprintf(tmp, 64, ".settings-%s", id);
    int fd = openat(s->dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(fd < 0) return false;
    size_t left = strlen(text);
    while(left && !fault("full")) {
        ssize_t n = write(fd, text, fault("short") ? 1 : left);
        if(n < 0 && errno == EINTR) continue;
        if(n <= 0) break;
        text += n;
        left -= n;
    }
    bool ok = !left && !fault("file-sync") && !fsync(fd);
    if(close(fd) || fault("close")) ok = false;
    if(!ok) unlinkat(s->dir, tmp, 0);
    return ok;
}

static bool publish(const store_t * s, const char * tmp, const char * name)
{
    if(same_directory(s) && !fault(name) && !renameat(s->dir, tmp, s->dir, name)) return true;
    unlinkat(s->dir, tmp, 0);
    return false;
}

static bool replace(const store_t * s, const char * name, const char * text)
{
    char tmp[64];
    return prepare(s, tmp, text) && publish(s, tmp, name) && !fault("aux-sync") && !fsync(s->dir);
}

static bool marker_valid(int dir, bool * missing)
{
    char * text;
    file_status_t status = read_file(dir, MARKER, &text);
    *missing             = status == MISSING;
    bool ok              = *missing || (status == VALID && !strcmp(text, "1"));
    g_free(text);
    return ok;
}

static const char * uncertain(store_t * s)
{
    s->state  = UNCERTAIN;
    s->reason = "CommitUncertain";
    return s->reason;
}

static bool save(store_t * s, const preferences_t * next, bool reset)
{
    char tmp[64];
    char * text = config_encode(next);
    bool ok     = prepare(s, tmp, text);
    cJSON_free(text);
    if(!ok) return false;
    char * old = s->current.revision ? config_encode(&s->current) : NULL;
    if(s->current.revision && !old) ok = false;
    if(ok && s->state == RECOVERED) ok = replace(s, MAIN, old);
    if(ok && reset) {
        ok = same_directory(s) && (unlinkat(s->dir, BACKUP, 0) == 0 || errno == ENOENT) && !fault("reset-sync") &&
             !fsync(s->dir);
    } else if(ok && old)
        ok = replace(s, BACKUP, old);
    cJSON_free(old);
    if(!ok) {
        unlinkat(s->dir, tmp, 0);
        return false;
    }
    if(!publish(s, tmp, MAIN)) return false;
    if(fault("main-sync") || fsync(s->dir) || !same_directory(s) ||
       (!s->current.revision && !replace(s, MARKER, "1"))) {
        uncertain(s);
        return false;
    }
    s->current = *next;
    s->state   = READY;
    s->source  = "main";
    return true;
}

void store_close(store_t * s)
{
    if(s->dir >= 0) close(s->dir);
    s->dir = -1;
}

void store_load(store_t * s)
{
    *s           = (store_t){.state = READ_ONLY, .dir = -1, .source = "none", .reason = ""};
    int fw       = firmware();
    bool factory = read_config(fw, "defaults.json", true, &s->current) == VALID;
    if(factory) s->source = "defaults";
    hardware(s, fw);
    if(fw >= 0) close(fw);

    int data = userdata(&s->mount, &s->readonly);
    if(data < 0) {
        s->reason = "NoMount";
        return;
    }
    s->dir = system_dir(data, factory && !s->readonly);
    if(s->dir < 0) {
        s->reason = !factory ? "InvalidDefaults" : s->readonly ? "ReadOnlyMount" : "StorageError";
        return;
    }
    preferences_t main_file = {0}, backup = {0};
    file_status_t a = read_config(s->dir, MAIN, false, &main_file);
    file_status_t b = read_config(s->dir, BACKUP, false, &backup);
    if(a == VALID) {
        s->current = main_file;
        s->source  = "main";
    } else if(b == VALID) {
        s->current = backup;
        s->source  = "backup";
    }
    bool missing;
    if(!factory)
        s->reason = "InvalidDefaults";
    else if(s->readonly)
        s->reason = "ReadOnlyMount";
    else if(a == INACCESSIBLE || b == INACCESSIBLE || !same_directory(s))
        s->reason = "StorageError";
    else if(a == UNSUPPORTED || b == UNSUPPORTED)
        s->reason = "UnsupportedSchema";
    else if(!marker_valid(s->dir, &missing))
        s->reason = "InvalidMarker";
    else if(s->current.revision == UINT32_MAX)
        s->reason = "RevisionExhausted";
    else if(fault("main-sync") || fsync(s->dir))
        uncertain(s);
    else if(s->current.revision) {
        if(missing && !replace(s, MARKER, "1"))
            uncertain(s);
        else
            s->state = a == VALID ? READY : RECOVERED;
    } else if(a == MISSING && b == MISSING && missing) {
        preferences_t initial = s->current;
        initial.revision      = 1;
        if(!legacy(s, &initial))
            s->reason = "LegacyError";
        else if(!save(s, &initial, false) && s->state != UNCERTAIN)
            s->reason = "WriteFailed";
    } else {
        s->state  = NEEDS_RESET;
        s->reason = "NoValidCopy";
    }
}

/* Recheck the authoritative copy and both target paths. A replacement by
 * another mount, a newer writer or a damaged file must force a fresh epoch. */
static bool unchanged(const store_t * s)
{
    preferences_t a = {0}, b = {0};
    bool missing;
    file_status_t main_status   = read_config(s->dir, MAIN, false, &a);
    file_status_t backup_status = read_config(s->dir, BACKUP, false, &b);
    if(main_status >= UNSUPPORTED || backup_status >= UNSUPPORTED || !marker_valid(s->dir, &missing)) return false;
    if(s->state == NEEDS_RESET) return main_status != VALID && backup_status != VALID;
    const preferences_t * p = main_status == VALID ? &a : &b;
    return !missing && p->revision == s->current.revision && !pref_diff(&s->current, p) &&
           (main_status == VALID || s->state == RECOVERED);
}

const char * store_commit(store_t * s, const preferences_t * next, bool reset)
{
    if(s->state == UNCERTAIN) return "CommitUncertain";
    if(s->state == READ_ONLY || (!reset && s->state == NEEDS_RESET)) return "ReadOnly";
    if(!same_directory(s) || !unchanged(s)) {
        s->state  = READ_ONLY;
        s->reason = "StorageChanged";
        return "ReadOnly";
    }
    preferences_t p = *next;
    if(reset) {
        int fw     = firmware();
        bool valid = read_config(fw, "defaults.json", true, &p) == VALID;
        if(fw >= 0) close(fw);
        if(!valid) {
            s->state  = READ_ONLY;
            s->reason = "InvalidDefaults";
            return "ReadOnly";
        }
    }
    if(!pref_valid(&p)) return "InvalidChange";
    bool changed = !s->current.revision || pref_diff(&s->current, &p);
    if(!changed && !reset) return NULL;
    p.revision = s->current.revision + changed;
    if(!save(s, &p, reset)) return s->state == UNCERTAIN ? "CommitUncertain" : "WriteFailed";
    s->reason = "";
    if(p.revision == UINT32_MAX) {
        s->state  = READ_ONLY;
        s->reason = "RevisionExhausted";
    }
    return NULL;
}
