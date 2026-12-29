#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* renameat2: create only if still absent */
#endif
#include "pgs_paths.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PGS_DEFAULT_SHARE_DIR
#define PGS_DEFAULT_SHARE_DIR "/usr/lib/pgs"
#endif

static pgs_app_paths_t current;

const char * pgs_share_dir(void)
{
    const char * share = getenv("PGS_SHARE_DIR");
    return share && *share ? share : PGS_DEFAULT_SHARE_DIR;
}

const char * pgs_data_dir(void)
{
    const char * data = getenv("PGS_DATA_DIR");
    if(data && *data) return data;
#if defined(PC_SIM) && PC_SIM
    return ".sim-run/data";
#else
    return "/userdata/pgs";
#endif
}

static bool relative_path(const char * path)
{
    if(!path || !*path) return false;
    for(;;) {
        size_t n = strcspn(path, "/");
        if(!n || (n == 1 && *path == '.') || (n == 2 && !strncmp(path, "..", 2))) return false;
        if(!path[n]) return true;
        path += n + 1;
    }
}

bool pgs_path_join(char dest[PGS_PATH_MAX], const char * root, const char * relative)
{
    if(root && *root && relative_path(relative)) {
        int n = snprintf(dest, PGS_PATH_MAX, "%s/%s", root, relative);
        if(n > 0 && n < PGS_PATH_MAX) return true;
    }
    dest[0] = 0;
    return false;
}

static char * read_text_at(int dir, const char * path)
{
    if(!path || !*path) return NULL;
    int fd = openat(dir, path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) return NULL;
    struct stat st;
    char * text = NULL;
    if(!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && st.st_size <= 65536) {
        size_t size = (size_t)st.st_size;
        text        = malloc(size + 1);
        if(text) {
            size_t pos = 0;
            while(pos < size) {
                ssize_t got = read(fd, text + pos, size - pos);
                if(got < 0 && errno == EINTR) continue;
                if(got <= 0) break;
                pos += (size_t)got;
            }
            text[size] = 0;
            if(pos != size || memchr(text, 0, size)) {
                free(text);
                text = NULL;
            }
        }
    }
    close(fd);
    return text;
}

char * read_text_file(const char * path)
{
    return read_text_at(AT_FDCWD, path);
}

static const char * field(const cJSON * object, const char * key)
{
    const cJSON * value = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(value) ? value->valuestring : NULL;
}

static bool app_dir(char dest[PGS_PATH_MAX], const char * root, const char * id)
{
    int n = snprintf(dest, PGS_PATH_MAX, "%s/apps/%s", root, id);
    return n > 0 && n < PGS_PATH_MAX;
}

static const cJSON * core_dependency(const cJSON * info)
{
    const cJSON * deps = cJSON_GetObjectItemCaseSensitive(info, "dependencies");
    return cJSON_GetObjectItemCaseSensitive(deps, "pgs_core");
}

/* The launcher may run a different core from the app it is inspecting.
 * Inspect its exact release slot instead of comparing it to our own. */
static bool runtime_available(const cJSON * core, const char * share, bool source, char path[PGS_PATH_MAX])
{
    const char * version = field(core, "version");
    if(!version || strlen(version) > 32) return false;
    const char * p = version;
    for(unsigned i = 0; i < 3; i++) {
        size_t n = strspn(p, "0123456789");
        if(!n || n > 9 || (n > 1 && *p == '0')) return false;
        p += n;
        if(i != 2 && *p++ != '.') return false;
    }
    if(*p && strcmp(p, "-dev")) return false;
    if(source) return true;
    const char * name   = field(core, "soname");
    const char prefix[] = "libpgs_core_";
    if(!name || strncmp(name, prefix, sizeof(prefix) - 1)) return false;
    const char * suffix = name + sizeof(prefix) - 1;
    if(strspn(suffix, "0123456789abcdef") != 16 || strncmp(suffix + 16, ".so.", 4) || strcmp(suffix + 20, version))
        return false;
    int n = snprintf(path, PGS_PATH_MAX, "%s/libs/pgs_core/%s/%s", share, version, name);
    struct stat st;
    return n > 0 && n < PGS_PATH_MAX && !lstat(path, &st) && S_ISREG(st.st_mode) && !access(path, R_OK);
}

cJSON * pgs_load_manifest(pgs_app_paths_t * p, const char * share, const char * id)
{
    static const char valid[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
    *p                        = (pgs_app_paths_t){0};
    if(!share || !*share || !id || !*id || id[strspn(id, valid)] || strlen(id) > 100) return NULL;
    char path[PGS_PATH_MAX];
    struct stat st;
    if(!app_dir(p->dir, share, id) || lstat(p->dir, &st) || !S_ISDIR(st.st_mode) ||
       !pgs_path_join(path, p->dir, "info.json"))
        return NULL;
    strcpy(p->meta, p->dir);
#if defined(PC_SIM) && PC_SIM
    if(lstat(path, &st) && errno == ENOENT) {
        if(!pgs_path_join(p->meta, p->dir, "base") || !pgs_path_join(path, p->meta, "info.json")) return NULL;
        p->source = true;
    }
#endif
    char * text = read_text_file(path);
    if(!text) return NULL;
    cJSON * root = cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    if(!root) return NULL;

    const cJSON * paths   = cJSON_GetObjectItemCaseSensitive(root, "paths");
    const char * entry    = field(paths, "executable");
    const char * config   = field(paths, "config");
    const char * defaults = field(paths, "defaults");
    const char * hardware = field(paths, "hardware");
    char expected[128];
    snprintf(expected, sizeof(expected), "com.pgsapp.%s.service", id);
    const char * package = field(root, "package");
    if(!package || strcmp(package, expected) || !entry || strncmp(entry, "pgs_", 4) || strcmp(entry + 4, id) ||
       !pgs_path_join(path, p->dir, entry) ||
       (!p->source && (lstat(path, &st) || !S_ISREG(st.st_mode) || access(path, X_OK))) ||
       !app_dir(p->data, pgs_data_dir(), id) || !pgs_path_join(p->config, p->data, config) || !defaults ||
       strncmp(defaults, "resources/", 10) || !pgs_path_join(p->defaults, p->dir, defaults) ||
       (cJSON_HasObjectItem(paths, "hardware") && !pgs_path_join(p->hardware, p->dir, hardware))) {
        cJSON_Delete(root);
        p->config[0] = p->data[0] = 0;
        return NULL;
    }
    p->runtime_available = runtime_available(core_dependency(root), share, p->source, path);
    return root;
}

static bool seed_config(const pgs_app_paths_t * p);

bool pgs_paths_init(const char * id)
{
    cJSON * info = pgs_load_manifest(&current, pgs_share_dir(), id);
    if(!info) return false;
    bool ready = current.runtime_available;
#ifdef PGS_CORE_VERSION
    const cJSON * core = core_dependency(info);
    ready              = ready && !strcmp(field(core, "version"), PGS_CORE_VERSION);
    if(ready && !current.source) ready = !strcmp(field(core, "soname"), PGS_CORE_SONAME);
#endif
    cJSON_Delete(info);
    if(!ready) return false;
    /* The device remains usable when userdata is not mounted. Consumers
     * can still read the package defaults, but must not write to rootfs. */
    if(!seed_config(&current)) fprintf(stderr, "pgs: cannot initialize %s; keeping existing files\n", current.config);
    return true;
}

const pgs_app_paths_t * pgs_paths(void)
{
    return &current;
}

#define DIR_FLAGS (O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)

static int open_dir(int parent, const char * name, bool create)
{
    int fd = openat(parent, name, DIR_FLAGS);
    if(fd >= 0 || !create || errno != ENOENT) return fd;
    if(mkdirat(parent, name, 0700) && errno != EEXIST) return -1;
    return openat(parent, name, DIR_FLAGS);
}

/* Anchor the whole path walk to directory descriptors. A link in a nested
 * configuration path must not turn a reset into a write to another app. */
static int parent_dir(const char * root, const char * file, bool create)
{
    size_t len = strlen(root);
    if(!len || strlen(file) >= PGS_PATH_MAX || strncmp(file, root, len) || file[len] != '/' ||
       !relative_path(file + len + 1)) {
        errno = EINVAL;
        return -1;
    }
    int dir = open_dir(AT_FDCWD, root, create);
    if(dir < 0) return -1;
    char path[PGS_PATH_MAX];
    strcpy(path, file + len + 1);
    char * component = path;
    char * end;
    while((end = strchr(component, '/'))) {
        *end      = 0;
        int next  = open_dir(dir, component, create);
        int error = errno;
        close(dir);
        if(next < 0) {
            errno = error;
            return -1;
        }
        dir       = next;
        component = end + 1;
    }
    return dir;
}

static const char * leaf(const char * path)
{
    const char * slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int data_parent(const char * file, bool create)
{
    const char * root = pgs_data_dir();
    size_t len        = strlen(root);
    if(strncmp(file, root, len) || strncmp(file + len, "/apps/", 6) || !strcmp(root, pgs_share_dir())) {
        errno = EINVAL;
        return -1;
    }
#if !defined(PC_SIM) || !PC_SIM
    if(!strcmp(root, "/userdata/pgs")) {
        struct stat fs, data;
        if(stat("/", &fs) || stat("/userdata", &data) || data.st_dev == fs.st_dev) {
            errno = ENODEV;
            return -1;
        }
    }
#endif
    return parent_dir(root, file, create);
}

bool pgs_data_exists(const char * dir)
{
    int parent = data_parent(dir, false);
    if(parent < 0) return false;
    int fd    = open_dir(parent, leaf(dir), false);
    int error = errno;
    close(parent);
    if(fd < 0) {
        errno = error;
        return false;
    }
    close(fd);
    return true;
}

static int config_parent(const pgs_app_paths_t * p, bool create)
{
    size_t n = strlen(p->data);
    struct stat pkg, data;
    if(!n || strncmp(p->config, p->data, n) || p->config[n] != '/' || lstat(p->dir, &pkg) || !S_ISDIR(pkg.st_mode) ||
       (!stat(p->data, &data) && pkg.st_dev == data.st_dev && pkg.st_ino == data.st_ino)) {
        errno = EINVAL;
        return -1;
    }
    return data_parent(p->config, create);
}

static bool private_file(int dir, const char * name, bool allow_missing)
{
    struct stat st;
    if(fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW)) return allow_missing && errno == ENOENT;
    if(S_ISREG(st.st_mode) && st.st_nlink == 1) return true;
    errno = EINVAL;
    return false;
}

char * pgs_read_config(const pgs_app_paths_t * p)
{
    int dir = config_parent(p, false);
    if(dir < 0) return NULL;
    const char * name = leaf(p->config);
    char * text       = private_file(dir, name, false) ? read_text_at(dir, name) : NULL;
    close(dir);
    return text;
}

/* Never replace an existing preference when two processes start at once.
 * A normal save uses rename instead, also on the same filesystem. */
static bool publish(int dir, const char * name, const void * bytes, size_t size, bool initial)
{
    if(!private_file(dir, name, true)) return false;
    char tmp[64];
    int fd = -1;
    for(unsigned i = 0; i < 32; i++) {
        snprintf(tmp, sizeof(tmp), ".pgs-%ld-%u", (long)getpid(), i);
        if(!strcmp(tmp, name)) continue;
        fd = openat(dir, tmp, O_CREAT | O_EXCL | O_CLOEXEC | O_WRONLY, 0600);
        if(fd >= 0 || errno != EEXIST) break;
    }
    if(fd < 0) return false;
    size_t pos = 0;
    while(pos < size) {
        ssize_t n = write(fd, (const char *)bytes + pos, size - pos);
        if(n < 0 && errno == EINTR) continue;
        if(n <= 0) break;
        pos += n;
    }
    bool ok = pos == size && !fsync(fd);
    if(close(fd)) ok = false;
    if(ok && !renameat2(dir, tmp, dir, name, initial ? RENAME_NOREPLACE : 0)) {
        fsync(dir);
        return true;
    }
    ok = ok && initial && errno == EEXIST && private_file(dir, name, false);
    unlinkat(dir, tmp, 0);
    return ok;
}

bool pgs_write_config(const pgs_app_paths_t * p, const char * text)
{
    if(!text) return false;
    int dir = config_parent(p, true);
    if(dir < 0) return false;
    bool ok = publish(dir, leaf(p->config), text, strlen(text), false);
    close(dir);
    return ok;
}

/* Only text preferences are templates. A theme or ROM is a resource
 * referenced BY the selection template, never copied into userdata. */
static char * factory_config(const pgs_app_paths_t * p)
{
    int dir = parent_dir(p->dir, p->defaults, false);
    if(dir < 0) return NULL;
    char * text = read_text_at(dir, leaf(p->defaults));
    close(dir);
    if(!text) return NULL;
    bool valid       = *text != 0;
    const char * ext = strrchr(leaf(p->config), '.');
    if(ext && !strcmp(ext, ".json")) {
        cJSON * json = cJSON_ParseWithOpts(text, NULL, true);
        valid        = cJSON_IsObject(json);
        cJSON_Delete(json);
    } else if(!strcmp(leaf(p->config), "current")) {
        char path[PGS_PATH_MAX];
        size_t n = strcspn(text, "\r\n");
        char end = text[n];
        text[n]  = 0;
        struct stat st;
        valid = !strncmp(text, "app:resources/", 14) && pgs_path_join(path, p->dir, text + 4) && !lstat(path, &st) &&
                S_ISREG(st.st_mode) && !access(path, R_OK);
        text[n] = end;
    }
    if(valid) return text;
    free(text);
    return NULL;
}

static bool seed_config(const pgs_app_paths_t * p)
{
    int dir = config_parent(p, true);
    if(dir < 0) return false;
    const char * name = leaf(p->config);
    bool ok           = private_file(dir, name, false);
    if(!ok && errno == ENOENT) {
        char * text = factory_config(p);
        ok          = text && publish(dir, name, text, strlen(text), true);
        free(text);
    }
    close(dir);
    return ok;
}

static bool clear_config(const pgs_app_paths_t * p, bool commit)
{
    int dir = config_parent(p, false);
    if(dir < 0) return false;
    const char * name = leaf(p->config);
    /* Verify the recovery source before allowing the only destructive step.
     * Do not delete a link, a directory, the whole data tree or a fallback. */
    char * factory = factory_config(p);
    bool ok        = factory && private_file(dir, name, false) && (!commit || !unlinkat(dir, name, 0));
    if(ok && commit) fsync(dir);
    free(factory);
    close(dir);
    return ok;
}

bool pgs_can_clear_config(const pgs_app_paths_t * p)
{
    return clear_config(p, false);
}

bool pgs_clear_config(const pgs_app_paths_t * p)
{
    return clear_config(p, true);
}

char * pgs_read_data(const char * relative)
{
    char path[PGS_PATH_MAX];
    if(!pgs_path_join(path, current.data, relative)) return NULL;
    int dir = data_parent(path, false);
    if(dir < 0) return NULL;
    char * text = read_text_at(dir, leaf(path));
    close(dir);
    return text;
}

bool pgs_write_data(const char * relative, const void * bytes, size_t size)
{
    char path[PGS_PATH_MAX];
    if(!bytes || !pgs_path_join(path, current.data, relative)) return false;
    int dir = data_parent(path, true);
    if(dir < 0) return false;
    bool ok = publish(dir, leaf(path), bytes, size, false);
    close(dir);
    return ok;
}

bool pgs_data_file(char dest[PGS_PATH_MAX], const char * relative)
{
    if(!pgs_path_join(dest, current.data, relative)) return false;
    int dir = data_parent(dest, true);
    if(dir < 0) return false;
    bool ok = private_file(dir, leaf(dest), true);
    close(dir);
    return ok;
}

FILE * pgs_open_log(const char * name)
{
    char path[PGS_PATH_MAX];
    if(!pgs_path_join(path, current.data, name)) return NULL;
    int dir = data_parent(path, true);
    if(dir < 0) return NULL;
    int fd = -1;
    if(private_file(dir, leaf(path), true))
        fd = openat(dir, leaf(path), O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    close(dir);
    if(fd < 0) return NULL;
    FILE * f = fdopen(fd, "a");
    if(!f) close(fd);
    return f;
}

bool pgs_save_selection(const char * path)
{
    if(!path || strpbrk(path, "\r\n")) return false;
    const char * roots[] = {current.dir, current.data};
    const char * tags[]  = {"app:", "data:"};
    for(unsigned i = 0; i < 2; i++) {
        size_t len = strlen(roots[i]);
        if(strncmp(path, roots[i], len) || path[len] != '/') continue;
        char value[PGS_PATH_MAX + 8];
        if(strlen(path) >= PGS_PATH_MAX || !relative_path(path + len + 1)) return false;
        snprintf(value, sizeof(value), "%s%s", tags[i], path + len + 1);
        return pgs_write_config(&current, value);
    }
    /* Compatibility for files picked from the original external import directories. */
    return !strncmp(path, "/userdata/", 10) && relative_path(path + 10) && pgs_write_config(&current, path);
}

static bool resolve_selection(char dest[PGS_PATH_MAX], char * value)
{
    if(!value) return false;
    value[strcspn(value, "\r\n")] = 0;
    bool ok                       = false;
    if(!strncmp(value, "app:", 4))
        ok = pgs_path_join(dest, current.dir, value + 4);
    else if(!strncmp(value, "data:", 5))
        ok = pgs_path_join(dest, current.data, value + 5);
    else if(!strncmp(value, "/userdata/", 10))
        ok = pgs_path_join(dest, "/userdata", value + 10);
    struct stat st;
    return ok && !lstat(dest, &st) && S_ISREG(st.st_mode) && !access(dest, R_OK);
}

const char * pgs_load_selection(char dest[PGS_PATH_MAX])
{
    char * value = pgs_read_config(&current);
    bool ok      = resolve_selection(dest, value);
    free(value);
    if(!ok) {
        value = factory_config(&current);
        ok    = resolve_selection(dest, value);
        free(value);
    }
    if(!ok) dest[0] = 0;
    return dest;
}
