#include "backend/apps_backend.h"
#include "pgs_paths.h"
#include "storage.h"
#include "packages.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Demo hints are used only outside a managed installation (source/PC previews). */
static const struct
{
    const char *id, *version;
} updates[] = {
    {"benchmark", "0.2.0"},
    {"helloworld", "0.2.0"},
    {"keyboard", "0.1.1"},
    {"sushi", "0.2.1"},
};

static const char * preview_update(const app_record_t * app)
{
    if(strcmp(app->version, "0.1.0")) return NULL;
    for(size_t i = 0; i < sizeof(updates) / sizeof(updates[0]); i++)
        if(!strcmp(app->id, updates[i].id)) return updates[i].version;
    return NULL;
}

static void release_record(app_record_t * app)
{
    free(app->id);
    free(app->name);
    free(app->version);
    free(app->icon_path);
    free(app->share);
    free(app->config_path);
    free(app->offers);
}

static void release(app_catalog_t * catalog)
{
    packages_release(catalog);
    for(int i = 0; i < catalog->count; i++) release_record(&catalog->items[i]);
    free(catalog->root);
    free(catalog->local);
    free(catalog->items);
    memset(catalog, 0, sizeof(*catalog));
}

static bool nonempty(const cJSON * item)
{
    return cJSON_IsString(item) && item->valuestring[0];
}

static bool append(app_catalog_t * catalog, const char * share, const char * id, const pgs_app_paths_t * paths,
                   const cJSON * root)
{
    const cJSON * names = cJSON_GetObjectItemCaseSensitive(root, "name");
    const cJSON * name  = cJSON_GetObjectItemCaseSensitive(names, "zh-cn");
    if(!nonempty(name)) name = cJSON_GetObjectItemCaseSensitive(names, "en");
    const cJSON * version = cJSON_GetObjectItemCaseSensitive(root, "version");
    const cJSON * order   = cJSON_GetObjectItemCaseSensitive(root, "index");
    if(!nonempty(name) || !nonempty(version)) return true;
    char icon[PGS_PATH_MAX];
    if(!pgs_path_join(icon, paths->meta, "icon.png")) return true;
    if(catalog->count >= INT_MAX || (size_t)catalog->count >= SIZE_MAX / sizeof(app_record_t)) return false;
    /* Publish only a fully allocated record. On failure the original catalog
     * remains valid and owns none of the candidate's fields. */
    app_record_t next = {.id          = strdup(id),
                         .name        = strdup(name->valuestring),
                         .version     = strdup(version->valuestring),
                         .icon_path   = strdup(icon),
                         .share       = strdup(share),
                         .config_path = strdup(paths->config),
                         .source      = paths->source,
                         .order       = cJSON_IsNumber(order) ? order->valueint : INT_MAX};
    if(!next.id || !next.name || !next.version || !next.icon_path || !next.share || !next.config_path) {
        release_record(&next);
        return false;
    }
    app_record_t * items = realloc(catalog->items, (size_t)(catalog->count + 1) * sizeof(*items));
    if(!items) {
        release_record(&next);
        return false;
    }
    catalog->items     = items;
    app_record_t * app = &items[catalog->count++];
    *app               = next;
    if(pgs_path_join(icon, paths->dir, ".pgs-origin.json")) {
        char * text             = read_text_file(icon);
        cJSON * receipt         = text ? cJSON_ParseWithOpts(text, NULL, true) : NULL;
        const cJSON * publisher = cJSON_GetObjectItemCaseSensitive(receipt, "source");
        const cJSON * label     = cJSON_GetObjectItemCaseSensitive(receipt, "label");
        const cJSON * method    = cJSON_GetObjectItemCaseSensitive(receipt, "method");
        const cJSON * digest    = cJSON_GetObjectItemCaseSensitive(receipt, "sha256");
        const cJSON * signer    = cJSON_GetObjectItemCaseSensitive(receipt, "publisher");
        if(!paths->source && nonempty(signer) && strlen(signer->valuestring) == 64 &&
           strspn(signer->valuestring, "0123456789abcdef") == 64)
            strcpy(app->signer, signer->valuestring);
        if(nonempty(digest) && strlen(digest->valuestring) == 64) strcpy(app->origin_digest, digest->valuestring);
        if(nonempty(publisher) && strlen(publisher->valuestring) < sizeof(app->origin))
            strcpy(app->origin, publisher->valuestring);
        if(nonempty(label) && strlen(label->valuestring) < sizeof(app->origin_label))
            strcpy(app->origin_label, label->valuestring);
        app->offline = nonempty(method) && !strcmp(method->valuestring, "offline");
        cJSON_Delete(receipt);
        free(text);
    }
    return true;
}

static int compare(const void * a, const void * b)
{
    const app_record_t *x = a, *y = b;
    if(x->order != y->order) return x->order < y->order ? -1 : 1;
    return strcmp(x->id, y->id);
}

static bool load(app_catalog_t * catalog, const char * share)
{
    char path[PGS_PATH_MAX];
    if(!pgs_path_join(path, share, "apps")) return false;
    DIR * dir = opendir(path);
    if(!dir) return false;
    pgs_app_paths_t * paths = malloc(sizeof(*paths));
    bool ok                 = paths != NULL;
    while(ok) {
        errno                 = 0;
        struct dirent * entry = readdir(dir);
        if(!entry) {
            ok = !errno;
            break;
        }
        const char * id = entry->d_name;
        if(id[0] == '.') continue;
        cJSON * root = pgs_load_manifest(paths, share, id);
        if(!root) continue;
        ok = append(catalog, share, id, paths, root);
        cJSON_Delete(root);
    }
    free(paths);
    closedir(dir);
    if(ok && catalog->count > 1) qsort(catalog->items, catalog->count, sizeof(app_record_t), compare);
    if(!ok || !packages_load(catalog, share)) {
        release(catalog);
        return false;
    }
    if(!catalog->root) {
        for(int i = 0; i < catalog->count; i++) {
            app_record_t * app  = &catalog->items[i];
            app->update_version = preview_update(app);
        }
    }
    return true;
}

static bool apply(app_record_t * app, app_action_t action)
{
    if(app->removed) return false;
    if(action == APP_UPDATE || action == APP_ROLLBACK) {
        /* Only unmanaged previews use apply() for version changes. */
        const char * target = action == APP_UPDATE ? app->update_version : app->rollback_version;
        if(!target || !*target || app->inventoried || app->offer ||
           strlen(app->version) >= sizeof(app->rollback_version))
            return false;
        char * version = strdup(target);
        if(!version) return false;
        if(action == APP_UPDATE)
            strcpy(app->rollback_version, app->version);
        else
            app->rollback_version[0] = '\0';
        free(app->version);
        app->version        = version;
        app->update_version = preview_update(app);
    } else if(action == APP_CLEAR_DATA && app->can_clear_config) {
        return platform_apps_clear_config(app);
    } else
        return false;
    return true;
}

const apps_backend_t platform_apps_backend = {.load    = load,
                                              .release = release,
                                              .measure = platform_apps_measure,
                                              .apply   = apply,
                                              .start   = packages_start,
                                              .poll    = packages_poll};
