#include "packages.h"
#include "deploy.h"
#include "pgs_paths.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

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

bool packages_version(const char * value)
{
    if(!value || strlen(value) > 32) return false;
    for(int i = 0; i < 3; i++) {
        size_t n = strspn(value, "0123456789");
        if(!n || n > 9 || (n > 1 && *value == '0')) return false;
        value += n;
        if(i != 2 && *value++ != '.') return false;
    }
    return !*value || !strcmp(value, "-dev");
}

/* A missing marker on an old device is NOT permission to replace a running dev build.
 * The active version and the comparison version are different in backup mode. */
static bool read_target(const cJSON * item, const char * installed, const char * version, bool * backup,
                        char previous[33], bool * conflict, bool current)
{
    const cJSON * marker = cJSON_GetObjectItemCaseSensitive(item, "backup_only");
    const cJSON * old    = cJSON_GetObjectItemCaseSensitive(item, "backup_current");
    if(*installed && !packages_version(installed)) return false;
    bool release = !strstr(version, "-dev");
    *backup      = cJSON_IsTrue(marker);
    if(*backup != (strstr(installed, "-dev") != NULL && release)) return false;
    if(*backup) {
        if(!cJSON_IsString(old)) return false;
        if(*old->valuestring && (!packages_version(old->valuestring) || strstr(old->valuestring, "-dev"))) return false;
        strcpy(previous, old->valuestring);
    } else if(old || (marker && !cJSON_IsFalse(marker)))
        return false;
    *conflict = !current && release && !strcmp(*backup ? previous : installed, version);
    return true;
}

/* Unprivileged display hints, never an install plan. Both worker commands
 * re-check the pinned source, signed catalog and the exact approved digest. */
static bool offer(app_catalog_t * catalog, const cJSON * item)
{
    const char *id = field(item, "id"), *name = field(item, "name"), *source = field(item, "source");
    const char *digest = field(item, "sha256"), *version = field(item, "version");
    if((*id >= '0' && *id <= '9') ||
       !token(id, 101, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") || !source_id(source) ||
       !packages_version(version) || strlen(digest) != 64 || strspn(digest, "0123456789abcdef") != 64 || !*name ||
       strlen(name) > 512)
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
    o->unsafe = !read_target(item, field(item, "installed"), version, &o->backup_only, o->backup_current, &o->conflict,
                             o->current);
    strcpy(o->source, source);
    strcpy(o->version, version);
    strcpy(o->digest, digest);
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
        if((*id >= '0' && *id <= '9') ||
           !token(id, sizeof(app->id), "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") ||
           !source_id(source) || !packages_version(version) || strlen(digest) != 64 ||
           strspn(digest, "0123456789abcdef") != 64 || !*name || strlen(name) >= sizeof(app->name))
            continue;
        strcpy(app->name, name);
        strcpy(app->id, id);
        strcpy(app->source, source);
        strcpy(app->version, version);
        strcpy(app->digest, digest);
        const char * installed = field(item, "installed");
        app->upgrade           = *installed != 0;
        app->unsafe = (!app->upgrade && !cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(item, "installed"))) ||
                      !read_target(item, installed, version, &app->backup_only, app->backup_current, &app->conflict,
                                   !strcmp(status, "not_newer"));
        if(!app->unsafe) strcpy(app->installed, installed);
        app->older = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "older"));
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
    load_sources(catalog);
    cJSON * json = system_json(catalog, "/userdata/pgs/cache/updates.json");
    if(!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(json, "offers"))) {
        cJSON_Delete(json);
        return true;
    }
    catalog->has_catalog     = true;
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
    /* Rebind version pointers only after the last realloc. A release for
     * a development build is not an update to the running application. */
    for(int i = 0; ok && i < catalog->count; i++) {
        app_record_t * app = &catalog->items[i];
        for(int j = 0; j < app->offer_count; j++) {
            const app_offer_t * o = &app->offers[j];
            if(o->unsafe || o->conflict || o->current) continue;
            if(o->backup_only)
                app->backup_available |= !*o->backup_current || o->update;
            else if(!app->update_version && (o->update || app->available))
                app->update_version = o->version;
        }
    }
    cJSON_Delete(json);
    return ok;
}

static bool still_current(app_catalog_t * catalog, const char * id, const char * installed, bool backup,
                          const char * previous)
{
    if(!catalog->inventory_ok) {
        catalog->error = PKG_ERR_UNSUPPORTED;
        return false;
    }
    for(int i = 0; i < catalog->count; i++) {
        const app_record_t * app = &catalog->items[i];
        if(app->available || strcmp(app->id, id)) continue;
        if(app->inventoried && !app->original_error && !strcmp(app->version, installed) &&
           (!backup || !strcmp(app->original_version, previous)))
            return true;
        catalog->error = app->original_error ? PKG_ERR_BACKUP : PKG_ERR_CHANGED;
        return false;
    }
    if(!*installed && catalog->inventory_complete && !strcmp(catalog->probe_id, id) && !catalog->probe_found)
        return true;
    catalog->error = PKG_ERR_CHANGED;
    return false;
}

void packages_release(app_catalog_t * catalog)
{
    deploy_release(catalog);
    package_release(&catalog->log);
}

bool packages_start(app_catalog_t * catalog, package_job_t job, int index)
{
    if(!catalog->root || catalog->log || catalog->deploy) return false;
    catalog->error  = PKG_ERR_NONE;
    catalog->worker = job;
    if(job == PKG_INVENTORY || job == PKG_LIST || job == PKG_PLAN || job == PKG_APPLY)
        return deploy_start(catalog, job, index);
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
    if(job == PKG_REFRESH)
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
        if(app->unsafe || app->conflict) {
            catalog->error = app->unsafe ? PKG_ERR_UNSUPPORTED : PKG_ERR_CHANGED;
            return false;
        }
        if(!still_current(catalog, app->id, app->installed, app->backup_only, app->backup_current)) return false;
        argv[n++] = "install-local";
        argv[n++] = "--inbox";
        if(strcmp(app->source, "official")) argv[n++] = "--allow-unofficial";
        if(app->older) argv[n++] = "--allow-downgrade";
        argv[n++] = "--expect";
        argv[n++] = app->digest;
        argv[n++] = "--";
        argv[n++] = app->file;
    } else {
        if(index < 0 || index >= catalog->count) return false;
        app_record_t * app = &catalog->items[index];
        if((job != PKG_INSTALL && job != PKG_DOWNLOAD) || !app->offer || app->offer->current) return false;
        if(app->offer->unsafe || app->offer->conflict) {
            catalog->error = app->offer->unsafe ? PKG_ERR_UNSUPPORTED : PKG_ERR_CHANGED;
            return false;
        }
        if(job == PKG_INSTALL && !still_current(catalog, app->id, app->available ? "" : app->version,
                                                app->offer->backup_only, app->offer->backup_current))
            return false;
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
    bool writing = job != PKG_REFRESH && job != PKG_DOWNLOAD && job != PKG_GITHUB_CHECK && job != PKG_LOCAL_SCAN &&
                   job != PKG_CACHE_SCAN;
    catalog->log = package_run(argv, NULL, writing);
    if(writing) catalog->inventory_ok = false;
    if(!catalog->log) catalog->error = PKG_ERR_IO;
    return catalog->log != NULL;
}

/* Legacy commands have no structured diagnostics. These are hints for failures
 * only; neither stdout nor stderr can prove that a write succeeded. */
static package_error_t failure(package_job_t job, int result, const char * text)
{
    bool install = job == PKG_INSTALL || job == PKG_LOCAL_INSTALL;
    if(result == -3) return PKG_ERR_UNSUPPORTED;
    if(result == -2) return install ? PKG_ERR_UNKNOWN : PKG_ERR_TIMEOUT;
    if(result == -4 || !text || !*text) return install ? PKG_ERR_UNKNOWN : PKG_ERR_IO;
    if(strstr(text, "timed out") || strstr(text, "timeout")) return PKG_ERR_TIMEOUT;
    if(strstr(text, "publisher key") || strstr(text, "source ID changed") || strstr(text, "signature") ||
       strstr(text, "pkeyutl") || strstr(text, "mismatch") || strstr(text, "signed index") || strstr(text, "digest"))
        return PKG_ERR_SIGNATURE;
    if(strstr(text, "space") || strstr(text, "Errno 28")) return PKG_ERR_SPACE;
    if(strstr(text, "temporarily unavailable") || strstr(text, "Errno 11")) return PKG_ERR_BUSY;
    if(strstr(text, "changed") || strstr(text, "already installed") || strstr(text, "not installed"))
        return PKG_ERR_CHANGED;
    if(strstr(text, "runtime") || strstr(text, "dependency")) return PKG_ERR_RUNTIME;
    if(strstr(text, "backup") || strstr(text, "original")) return PKG_ERR_BACKUP;
    if(strstr(text, "Connection") || strstr(text, "Network") || strstr(text, "urlopen")) return PKG_ERR_NETWORK;
    if(job == PKG_REFRESH || strstr(text, "refresh") || strstr(text, "catalog")) return PKG_ERR_CATALOG;
    if(job == PKG_GITHUB_CHECK || job == PKG_GITHUB_ADD || job == PKG_DOWNLOAD) return PKG_ERR_BAD_PACKAGE;
    return install ? PKG_ERR_UNKNOWN : PKG_ERR_IO;
}

int packages_poll(app_catalog_t * catalog, bool cancel)
{
    if(catalog->deploy) return deploy_poll(catalog, cancel);
    if(!catalog->log) return -1;
    const char * text = NULL;
    int result        = package_result(catalog->log, cancel, &text);
    if(!result) return 0;
    if(result < 0) catalog->error = failure(catalog->worker, result, text);
    package_release(&catalog->log);
    if(result < 0) return -1;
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
