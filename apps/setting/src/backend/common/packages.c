#include "packages.h"
#include "pgs_paths.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char ** environ;

static const char * field(const cJSON * obj, const char * name)
{
    const cJSON * value = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsString(value) ? value->valuestring : "";
}

static bool token(const char * value, size_t capacity, const char * alphabet)
{
    size_t n = strspn(value, alphabet);
    return n && n < capacity && !value[n];
}

static bool source_id(const char * id)
{
    return token(id, 65, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") && id[0] != '-';
}

/* Match the packager's numeric x.y.z ordering (e.g. 0.1.10 > 0.1.2).
 * After an exchange the backup contains the newer build, not a downgrade. */
static bool older_version(const char * previous, const char * current)
{
    int order = 0;
    for(int i = 0; i < 3; i++) {
        size_t a = strspn(previous, "0123456789"), b = strspn(current, "0123456789");
        char delim = i == 2 ? '\0' : '.';
        if(!a || !b || a > 9 || b > 9 || (a > 1 && *previous == '0') || (b > 1 && *current == '0') ||
           previous[a] != delim || current[b] != delim)
            return false;
        if(!order) order = a == b ? memcmp(previous, current, a) : (a < b ? -1 : 1);
        previous += a + 1;
        current += b + 1;
    }
    return order < 0;
}

static bool rollback_runtime(const char * share, const cJSON * info, char path[PGS_PATH_MAX])
{
    const cJSON * deps  = cJSON_GetObjectItemCaseSensitive(info, "dependencies");
    const cJSON * core  = cJSON_GetObjectItemCaseSensitive(deps, "pgs_core");
    const char *version = field(core, "version"), *name = field(core, "soname");
    if(!*version || !*name || strchr(version, '/') || strchr(name, '/')) return false;
    char slot[160];
    int n = snprintf(slot, sizeof(slot), "libs/pgs_core/%s/%s", version, name);
    struct stat st;
    return n > 0 && (size_t)n < sizeof(slot) && pgs_path_join(path, share, slot) && !lstat(path, &st) &&
           S_ISREG(st.st_mode) && !access(path, R_OK);
}

/* This is a display hint, not authorization. The package manager revalidates
 * the complete bundle and its exact runtime under the installation lock. */
static bool previous_bundle(const app_record_t * app, char version[33])
{
    char path[PGS_PATH_MAX], expected[128];
    struct stat st;
    int n = snprintf(path, sizeof(path), "%s/apps/.previous-%s", app->share, app->id);
    if(n < 0 || (size_t)n + sizeof("/info.json") > sizeof(path) || lstat(path, &st) || !S_ISDIR(st.st_mode))
        return false;
    strcpy(path + n, "/info.json");
    char * text = read_text_file(path);
    if(!text) return false;
    cJSON * info = cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    if(!info) return false;
    const char * target = field(info, "version");
    snprintf(expected, sizeof(expected), "com.pgsapp.%s.service", app->id);
    bool ok = (!cJSON_HasObjectItem(info, "id") || !strcmp(field(info, "id"), app->id)) &&
              !strcmp(expected, field(info, "package")) && older_version(target, app->version);
    snprintf(expected, sizeof(expected), "pgs_%s", app->id);
    int len = snprintf(path + n, sizeof(path) - n, "/%s", expected);
    ok = ok && !strcmp(expected, field(cJSON_GetObjectItemCaseSensitive(info, "paths"), "executable")) && len > 0 &&
         (size_t)len < sizeof(path) - n && !lstat(path, &st) && S_ISREG(st.st_mode) && !access(path, X_OK);
    ok = ok && rollback_runtime(app->share, info, path);
    if(ok) strcpy(version, target);
    cJSON_Delete(info);
    return ok;
}

/* Unprivileged display hints, never an install plan. Both worker commands
 * re-check the pinned source, signed catalog and the exact approved digest. */
static bool offer(app_catalog_t * catalog, const cJSON * item)
{
    const char *id = field(item, "id"), *name = field(item, "name"), *source = field(item, "source");
    const char *digest = field(item, "sha256"), *version = field(item, "version");
    if(!token(id, 101, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") || !source_id(source) ||
       !token(version, 33, "0123456789.") || strlen(digest) != 64 || strspn(digest, "0123456789abcdef") != 64 ||
       !*name || strlen(name) > 512)
        return true;
    const cJSON * size  = cJSON_GetObjectItemCaseSensitive(item, "size");
    const cJSON * bytes = cJSON_GetObjectItemCaseSensitive(item, "bytes");
    if(!cJSON_IsNumber(size) || !cJSON_IsNumber(bytes) || size->valueint <= 0 || bytes->valueint <= 0) return true;
    bool enabled = false;
    for(int i = 0; i < catalog->source_count; i++)
        if(!strcmp(catalog->sources[i].id, source)) enabled = catalog->sources[i].enabled;
    if(!enabled) return true;
    app_record_t * app = NULL;
    for(int i = 0; i < catalog->count; i++) {
        if(!strcmp(catalog->items[i].id, id)) {
            app = &catalog->items[i];
            break;
        }
    }
    if(!app) {
        if(!cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(item, "installed"))) return true;
        app_record_t * records = realloc(catalog->items, (size_t)(catalog->count + 1) * sizeof(*records));
        if(!records) return false;
        catalog->items = records;
        app            = &records[catalog->count++];
        *app           = (app_record_t){.id        = strdup(id),
                                        .name      = strdup(name),
                                        .version   = strdup(version),
                                        .available = true,
                                        .size_kib  = ((uint64_t)size->valueint + 1023) / 1024};
        if(!app->id || !app->name || !app->version) return false;
    } else if(app->available ? !cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(item, "installed"))
                             : strcmp(app->version, field(item, "installed")))
        return true;
    app_offer_t * offers = realloc(app->offers, (size_t)(app->offer_count + 1) * sizeof(*offers));
    if(!offers) return false;
    app->offers     = offers;
    app->offer      = offers;
    app_offer_t * o = &offers[app->offer_count++];
    *o              = (app_offer_t){.download_kib = ((uint64_t)bytes->valueint + 1023) / 1024,
                                    .size_kib     = ((uint64_t)size->valueint + 1023) / 1024,
                                    .cached       = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "cached")),
                                    .current      = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "current")),
                                    .older        = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "older")),
                                    .update       = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "update"))};
    strcpy(o->source, source);
    strcpy(o->version, version);
    strcpy(o->digest, digest);
    /* realloc can move the selected version strings. Rebind after the final append. */

    return true;
}

/* Index summaries can exceed the 64 KiB per-app config limit. The manager
 * publishes by rename, so the mapping stays on a single complete snapshot. */
static cJSON * snapshot(const char * path)
{
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) return NULL;
    struct stat st;
    cJSON * json = NULL;
    if(!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 2 * 1024 * 1024) {
        void * data = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if(data != MAP_FAILED) {
            json = cJSON_ParseWithLength(data, st.st_size);
            munmap(data, st.st_size);
        }
    }
    close(fd);
    return json;
}

static cJSON * system_json(const app_catalog_t * catalog, const char * suffix)
{
    char path[PGS_PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s%s", catalog->root, suffix);
    return n > 0 && n < PGS_PATH_MAX ? snapshot(path) : NULL;
}

static void load_sources(app_catalog_t * catalog)
{
    /* The official provider exists even on first boot, before any refresh.
     * Only the switch is mutable; the package manager owns its URL/key. */
    cJSON * config          = system_json(catalog, "/etc/pgs/sources.json");
    catalog->source_count   = 1;
    app_source_t * official = &catalog->sources[0];
    strcpy(official->id, "official");
    strcpy(official->label, "官方软件源");
    strcpy(official->project, "PhageStudioEscreen/escreen");
    official->enabled = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(config, "official_enabled"));
    const cJSON * item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(config, "sources"))
    {
        const char * id = field(item, "id");
        bool enabled    = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "enabled"));
        if(!strcmp(id, "official")) {
            official->enabled = enabled;
            continue;
        }
        if(!source_id(id) || catalog->source_count >= 16) continue;
        app_source_t * src = &catalog->sources[catalog->source_count++];
        strcpy(src->id, id);
        src->enabled      = enabled;
        const char *label = field(item, "label"), *url = field(item, "url");
        strcpy(src->label, *label && strlen(label) < sizeof(src->label) ? label : id);
        const char *prefix = "https://github.com/", *end = strstr(url, "/releases/latest/download/");
        if(end && (size_t)(end - url) > strlen(prefix) && !memcmp(url, prefix, strlen(prefix))) {
            size_t len = (size_t)(end - url) - strlen(prefix);
            if(len < sizeof(src->project)) {
                memcpy(src->project, url + strlen(prefix), len);
                src->project[len] = 0;
            }
        }
    }
    cJSON_Delete(config);
}

static bool load_local(app_catalog_t * catalog)
{
    cJSON * result        = system_json(catalog, "/userdata/pgs/cache/local.json");
    const cJSON * entries = cJSON_GetObjectItemCaseSensitive(result, "packages");
    int count             = cJSON_GetArraySize(entries);
    if(!cJSON_IsArray(entries) || count > 4096) {
        cJSON_Delete(result);
        return false;
    }
    local_app_t * items = count ? calloc(count, sizeof(*items)) : NULL;
    if(count && !items) {
        cJSON_Delete(result);
        return false;
    }
    int n = 0;
    const cJSON * item;
    cJSON_ArrayForEach(item, entries)
    {
        const char *file = field(item, "file"), *status = field(item, "status");
        if(!*file || strlen(file) >= sizeof(items->file) || strchr(file, '/')) continue;
        local_app_t * app = &items[n++];
        strcpy(app->file, file);
        const char *id = field(item, "id"), *name = field(item, "name"), *source = field(item, "source");
        const char *digest = field(item, "sha256"), *version = field(item, "version");
        if(!token(id, sizeof(app->id), "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") ||
           !source_id(source) || !token(version, sizeof(app->version), "0123456789.") || strlen(digest) != 64 ||
           strspn(digest, "0123456789abcdef") != 64 || !*name || strlen(name) >= sizeof(app->name))
            continue;
        strcpy(app->name, name);
        strcpy(app->id, id);
        strcpy(app->source, source);
        strcpy(app->version, version);
        strcpy(app->digest, digest);
        app->upgrade = *field(item, "installed") != 0;
        app->older   = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "older"));
        if(!strcmp(status, "ready")) app->status = LOCAL_READY;
        if(!strcmp(status, "not_newer")) app->status = LOCAL_OLD;
        if(!strcmp(status, "missing_runtime")) app->status = LOCAL_MISSING_LIB;
    }
    cJSON_Delete(result);
    free(catalog->local);
    catalog->local       = items;
    catalog->local_count = n;
    return true;
}

static bool load_publisher(app_catalog_t * catalog)
{
    cJSON * result = system_json(catalog, "/userdata/pgs/cache/github.json");
    const char *id = field(result, "id"), *digest = field(result, "fingerprint");
    bool ok =
        source_id(id) && strcmp(id, "official") && strlen(digest) == 64 && strspn(digest, "0123456789abcdef") == 64;
    if(ok) {
        strcpy(catalog->publisher, id);
        strcpy(catalog->fingerprint, digest);
    }
    cJSON_Delete(result);
    return ok;
}

bool packages_load(app_catalog_t * catalog, const char * share)
{
    char path[PGS_PATH_MAX];
    const char * root = "";
    if(strcmp(share, "/usr/lib/pgs")) {
        root = getenv("PGS_PKG_ROOT");
        if(!root || !*root || root[0] != '/' || !strcmp(root, "/") || !pgs_path_join(path, root, "usr/lib/pgs") ||
           strcmp(share, path))
            return true;
    }
#if defined(PC_SIM) && PC_SIM
    if(!*root) return true; /* A PC preview must never manage the host root. */
#endif
    catalog->root = strdup(root);
    if(!catalog->root) return false;
    /* Offline installs have a rollback slot even without a cached catalog. */
    for(int i = 0; i < catalog->count; i++) {
        app_record_t * app = &catalog->items[i];
        if(!app->source) previous_bundle(app, app->rollback_version);
    }
    load_sources(catalog);
    cJSON * json = system_json(catalog, "/userdata/pgs/cache/updates.json");
    if(!json) return true;
    const cJSON * failed     = cJSON_GetObjectItemCaseSensitive(json, "failed_sources");
    catalog->partial_refresh = cJSON_IsNumber(failed) && failed->valueint > 0;
    const cJSON * item;
    bool ok = true;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "offers"))
    {
        if(!offer(catalog, item)) {
            ok = false;
            break;
        }
    }
    if(ok)
        for(int i = 0; i < catalog->count; i++) {
            app_record_t * app = &catalog->items[i];
            for(int j = 0; j < app->offer_count; j++) {
                if(app->offers[j].update || app->available) {
                    app->update_version = app->offers[j].version;
                    break;
                }
            }
        }
    cJSON_Delete(json);
    return ok;
}

/* Pass the confirmed pair to the locked worker without changing the process
 * environment or the command line understood by older device images. */
static int spawn_rollback(pid_t * pid, char * argv[], const app_record_t * app)
{
    static const char prefix[] = "PGS_ROLLBACK_EXPECT=";
    char pin[sizeof(prefix) + 101 + 2 * 33];
    int len = snprintf(pin, sizeof(pin), "%s%s:%s:%s", prefix, app->id, app->version, app->rollback_version);
    if(len < 0 || (size_t)len >= sizeof(pin)) return EINVAL;
    size_t count = 0;
    while(environ[count]) count++;
    char ** env = calloc(count + 2, sizeof(*env));
    if(!env) return ENOMEM;
    size_t n = 0;
    for(size_t i = 0; i < count; i++)
        if(strncmp(environ[i], prefix, sizeof(prefix) - 1)) env[n++] = environ[i];
    env[n]     = pin;
    int result = posix_spawn(pid, argv[0], NULL, NULL, argv, env);
    free(env);
    return result;
}

bool packages_start(app_catalog_t * catalog, package_job_t job, int index)
{
    if(!catalog->root || catalog->child > 0) return false;
    char * tool = "/usr/bin/pgs-pkg";
    if(*catalog->root) {
        tool = getenv("PGS_PKG_BIN");
        if(!tool || !*tool) tool = "tools/pgs-pkg";
    }
    char * argv[22] = {tool};
    int n           = 1;
    if(*catalog->root) {
        argv[n++] = "--root";
        argv[n++] = catalog->root;
    }
    if(job == PKG_ROLLBACK) {
        if(index < 0 || index >= catalog->count) return false;
        app_record_t * app = &catalog->items[index];
        if(app->available || app->removed || !*app->rollback_version) return false;
        /* A concurrent install must not silently change the versions shown
         * in the confirmation dialog. Recheck both before starting the worker. */
        char path[PGS_PATH_MAX], version[33];
        int len = snprintf(path, sizeof(path), "%s/apps/%s/info.json", app->share, app->id);
        if(len < 0 || (size_t)len >= sizeof(path)) return false;
        cJSON * live = snapshot(path);
        bool match   = !strcmp(field(live, "version"), app->version);
        cJSON_Delete(live);
        if(!match || !previous_bundle(app, version) || strcmp(version, app->rollback_version)) return false;
        argv[n++] = "rollback";
        argv[n++] = app->id;
    } else if(job == PKG_REFRESH)
        argv[n++] = "refresh";
    else if(job == PKG_CACHE_SCAN || job == PKG_CLEAN) {
        static char * categories[] = {"installed", "pending", "old", "unused", "all"};
        argv[n++]                  = job == PKG_CLEAN ? "clean" : "cache";
        if(job == PKG_CLEAN) {
            if(index < 0 || index >= 5) return false;
            argv[n++] = "--category";
            argv[n++] = categories[index];
        }
    } else if(job == PKG_TOGGLE || job == PKG_RENAME || job == PKG_REMOVE) {
        if(index < 0 || index >= catalog->source_count) return false;
        app_source_t * src = &catalog->sources[index];
        argv[n++]          = "source";
        argv[n++] = job == PKG_RENAME ? "rename" : job == PKG_REMOVE ? "remove" : src->enabled ? "disable" : "enable";
        argv[n++] = src->id;
        if(job == PKG_RENAME) {
            argv[n++] = "--";
            argv[n++] = catalog->alias;
        }
    } else if(job == PKG_GITHUB_CHECK || job == PKG_GITHUB_ADD) {
        argv[n++] = "source";
        argv[n++] = job == PKG_GITHUB_CHECK ? "inspect-github" : "add-github";
        if(job == PKG_GITHUB_CHECK)
            argv[n++] = "--ui";
        else {
            argv[n++] = "--id";
            argv[n++] = catalog->publisher;
            argv[n++] = "--fingerprint";
            argv[n++] = catalog->fingerprint;
        }
        if(*catalog->replace) {
            argv[n++] = "--replace";
            argv[n++] = catalog->replace;
        }
        argv[n++] = "--";
        argv[n++] = catalog->project;
    } else if(job == PKG_LOCAL_SCAN) {
        argv[n++] = "scan-local";
    } else if(job == PKG_LOCAL_INSTALL) {
        if(index < 0 || index >= catalog->local_count || catalog->local[index].status != LOCAL_READY) return false;
        local_app_t * app = &catalog->local[index];
        argv[n++]         = "install-local";
        argv[n++]         = "--inbox";
        if(strcmp(app->source, "official")) argv[n++] = "--allow-unofficial";
        if(app->older) argv[n++] = "--allow-downgrade";
        argv[n++] = "--expect";
        argv[n++] = app->digest;
        argv[n++] = "--";
        argv[n++] = app->file;
    } else {
        if(index < 0 || index >= catalog->count) return false;
        app_record_t * app = &catalog->items[index];
        if(!app->offer) return false;
        argv[n++] = job == PKG_DOWNLOAD ? "download" : app->available ? "install" : "upgrade";
        argv[n++] = app->id;
        argv[n++] = "--source";
        argv[n++] = app->offer->source;
        argv[n++] = "--expect";
        argv[n++] = app->offer->digest;
        argv[n++] = "--version";
        argv[n++] = app->offer->version;
        if(job == PKG_INSTALL) {
            argv[n++] = "--offline";
            if(strcmp(app->offer->source, "official")) argv[n++] = "--allow-unofficial";
            if(app->offer->older) argv[n++] = "--allow-downgrade";
        }
    }
    pid_t pid;
    int result = job == PKG_ROLLBACK ? spawn_rollback(&pid, argv, &catalog->items[index])
                                     : posix_spawn(&pid, tool, NULL, NULL, argv, environ);
    if(result) return false;
    catalog->worker = job;
    catalog->child  = pid;
    return true;
}

int packages_poll(app_catalog_t * catalog, bool cancel)
{
    if(catalog->child <= 0) return -1;
    if(cancel) kill(catalog->child, SIGTERM);
    int status;
    pid_t pid = waitpid(catalog->child, &status, WNOHANG);
    if(!pid || (pid < 0 && errno == EINTR)) return 0;
    catalog->child = 0;
    if(pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) return -1;
    if(catalog->worker == PKG_CACHE_SCAN || catalog->worker == PKG_CLEAN) {
        static const char * keys[] = {"installed", "pending", "old", "unused", "all"};
        cJSON * usage              = system_json(catalog, "/userdata/pgs/cache/usage.json");
        if(!usage) return -1;
        for(int i = 0; i < 5; i++) {
            const cJSON * item      = cJSON_GetObjectItemCaseSensitive(usage, keys[i]);
            const cJSON * bytes     = cJSON_GetObjectItemCaseSensitive(item, "bytes");
            const cJSON * count     = cJSON_GetObjectItemCaseSensitive(item, "count");
            catalog->cache_bytes[i] = cJSON_IsNumber(bytes) && bytes->valuedouble >= 0 && bytes->valuedouble < 1e16
                                          ? (uint64_t)bytes->valuedouble
                                          : 0;
            catalog->cache_count[i] = cJSON_IsNumber(count) ? count->valueint : 0;
        }
        cJSON_Delete(usage);
        return 1;
    }
    if(catalog->worker == PKG_LOCAL_SCAN) return load_local(catalog) ? 1 : -1;
    if(catalog->worker == PKG_GITHUB_CHECK) return load_publisher(catalog) ? 1 : -1;
    return 1;
}
