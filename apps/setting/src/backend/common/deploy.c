#include "deploy.h"
#include "packages.h"
#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct deploy_worker
{
    package_job_t job;
    int index;
    package_plan_t plan;
    struct package_log * log;
};

static const char id_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789";
static const char hex[]      = "0123456789abcdef";

static cJSON * get(const cJSON * obj, const char * key)
{
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}

static bool object(const cJSON * obj)
{
    if(!cJSON_IsObject(obj)) return false;
    /* cJSON otherwise accepts duplicate fields and returns the first one. */
    const cJSON * member;
    int count = 0;
    cJSON_ArrayForEach(member, obj)
    {
        if(++count > 32 || get(obj, member->string) != member) return false;
    }
    return true;
}

static const char * text(const cJSON * obj, const char * key)
{
    const cJSON * value = get(obj, key);
    return cJSON_IsString(value) ? value->valuestring : "";
}

static bool valid_id(const char * id)
{
    size_t n = strspn(id, id_chars);
    return n && n <= 100 && !id[n] && (*id < '0' || *id > '9') && strcmp(id, "menu");
}

static bool source(const cJSON * obj)
{
    const char * value = text(obj, "source");
    return *value && *value != '-' && strlen(value) <= 64 &&
           !value[strspn(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789-")];
}

static bool sha(const char * value)
{
    return strlen(value) == 64 && strspn(value, hex) == 64;
}

static bool runtime(const char * name)
{
    static const char prefix[] = "libpgs_core_";
    if(strncmp(name, prefix, sizeof(prefix) - 1)) return false;
    const char * key = name + sizeof(prefix) - 1;
    return strspn(key, hex) == 16 && !strncmp(key + 16, ".so.", 4) && packages_version(key + 20);
}

static bool matches(const char * pick, const char * prefix, const char * id)
{
    size_t n = strlen(prefix);
    return !strncmp(pick, prefix, n) && !strcmp(pick + n, id);
}

static void reset(app_catalog_t * catalog, bool inventory)
{
    if(inventory) {
        catalog->inventory_complete = catalog->inventory_ok = catalog->probe_found = false;
    }
    for(int i = 0; i < catalog->count; i++) {
        app_record_t * app    = &catalog->items[i];
        app->rollback_pick[0] = app->rollback_version[0] = app->rollback_source[0] = 0;
        if(!inventory) continue;
        app->inventoried = app->original_error = app->system = false;
        app->uninstall_pick[0] = app->restore_pick[0] = app->active_source[0] = 0;
        app->original_version[0] = app->original_source[0] = 0;
    }
}

static app_record_t * installed(app_catalog_t * catalog, const char * id)
{
    for(int i = 0; i < catalog->count; i++) {
        app_record_t * app = &catalog->items[i];
        if(!app->available && !app->removed && !app->source && !strcmp(app->id, id)) return app;
    }
    return NULL;
}

static bool inventory_item(app_catalog_t * catalog, const cJSON * item)
{
    const char *id = text(item, "app"), *version = text(item, "version");
    if(!valid_id(id) || !matches(text(item, "pick"), "launch:", id) || !packages_version(version) || !source(item) ||
       !cJSON_IsBool(get(item, "system")))
        return false;
    /* A changed version or an unreadable local manifest must never look
     * like proof of a successful uninstall. */
    if(!strcmp(id, catalog->probe_id)) catalog->probe_found = true;
    app_record_t * app = installed(catalog, id);
    if(!app || strcmp(version, app->version)) return true;
    if(app->inventoried) return false;
    app->inventoried = true;
    app->system      = cJSON_IsTrue(get(item, "system"));
    strcpy(app->active_source, text(item, "source"));
    const cJSON * original = get(item, "original");
    if(get(item, "original_error")) {
        if(!cJSON_IsTrue(get(item, "original_error")) || original || get(item, "uninstall") || get(item, "restore"))
            return false;
        app->original_error = true;
    } else if(original) {
        const char *target = text(original, "version"), *restore = text(item, "restore");
        if(!object(original) || !strstr(version, "-dev") || !packages_version(target) || strstr(target, "-dev") ||
           !source(original) || !matches(restore, "restore:", id) || get(item, "uninstall"))
            return false;
        strcpy(app->original_version, target);
        strcpy(app->original_source, text(original, "source"));
        strcpy(app->restore_pick, restore);
    } else {
        const char * uninstall = text(item, "uninstall");
        if(get(item, "restore") || (get(item, "uninstall") && !matches(uninstall, "uninstall:", id))) return false;
        if(strcmp(id, "setting")) strcpy(app->uninstall_pick, uninstall);
    }
    return true;
}

static bool candidates(app_catalog_t * catalog, const cJSON * result, bool inventory)
{
    const cJSON *items = get(result, "items"), *complete = get(result, "installed_complete");
    const cJSON *skipped = get(result, "skipped"), *item;
    if(!cJSON_IsArray(items) || cJSON_GetArraySize(items) > 96 || !cJSON_IsNumber(skipped) || skipped->valueint < 0 ||
       skipped->valuedouble != skipped->valueint)
        return false;
    cJSON_ArrayForEach(item, items)
    {
        if(!object(item)) return false;
        if(inventory) {
            if(!inventory_item(catalog, item)) return false;
            continue;
        }
        /* list also contains uploads. Only an exact rollback choice paired
         * with a live inventory row is usable. A release behind a dev build
         * belongs to restore, even on first iteration in the previous slot. */
        const char *pick = text(item, "pick"), *id = text(item, "app"), *version = text(item, "version");
        if(!valid_id(id) || !matches(pick, "rollback:", id) || !packages_version(version) || !source(item)) continue;
        app_record_t * app = installed(catalog, id);
        if(!app || !app->inventoried || app->original_error ||
           (strstr(app->version, "-dev") && !strstr(version, "-dev")))
            continue;
        if(*app->rollback_pick) return false;
        strcpy(app->rollback_pick, pick);
        strcpy(app->rollback_version, version);
        strcpy(app->rollback_source, text(item, "source"));
    }
    if(inventory) {
        if(!cJSON_IsBool(complete) || cJSON_IsTrue(complete) != (skipped->valueint == 0)) return false;
        catalog->inventory_complete = cJSON_IsTrue(complete);
        catalog->inventory_ok       = true;
    }
    return true;
}

/* Bind the selected row by identity, never by index alone. The device checks
 * signed contents, runtime and exact slots again under the apply lock. */
static bool candidate(const app_catalog_t * catalog, int index, app_action_t action, package_plan_t * out)
{
    if(!catalog->inventory_ok || index < 0 || index >= catalog->count) return false;
    const app_record_t * app = &catalog->items[index];
    if(!app->inventoried || app->original_error || app->available || app->removed || !valid_id(app->id) ||
       !packages_version(app->version))
        return false;
    const char *pick, *target, *publisher, *prefix;
    if(action == APP_UNINSTALL && strcmp(app->id, "setting") && !*app->original_version) {
        pick      = app->uninstall_pick;
        prefix    = "uninstall:";
        target    = app->version;
        publisher = app->active_source;
    } else if(action == APP_RESTORE) {
        pick      = app->restore_pick;
        prefix    = "restore:";
        target    = app->original_version;
        publisher = app->original_source;
    } else if(action == APP_ROLLBACK) {
        pick      = app->rollback_pick;
        prefix    = "rollback:";
        target    = app->rollback_version;
        publisher = app->rollback_source;
    } else
        return false;
    if(!matches(pick, prefix, app->id) || !packages_version(target)) return false;
    *out = (package_plan_t){.action = action, .system = app->system};
    strcpy(out->id, app->id);
    strcpy(out->pick, pick);
    strcpy(out->current, app->version);
    strcpy(out->version, target);
    strcpy(out->source, publisher);
    return true;
}

static bool same(const package_plan_t * a, const package_plan_t * b)
{
    return a->action == b->action && a->system == b->system && !strcmp(a->id, b->id) && !strcmp(a->pick, b->pick) &&
           !strcmp(a->current, b->current) && !strcmp(a->version, b->version) && !strcmp(a->source, b->source);
}

static bool risks(package_plan_t * plan, cJSON * list)
{
    bool removed = false;
    const cJSON * entry;
    if(!cJSON_IsArray(list)) return false;
    cJSON_ArrayForEach(entry, list)
    {
        if(!cJSON_IsString(entry)) return false;
        const char * risk = entry->valuestring;
        bool * flag;
        if(!strcmp(risk, "exit_app"))
            flag = &plan->exit_app;
        else if(!strcmp(risk, "downgrade"))
            flag = &plan->downgrade;
        else if(!strcmp(risk, "unofficial"))
            flag = &plan->unofficial;
        else if(!strcmp(risk, plan->system ? "remove_system" : "remove_app"))
            flag = &removed;
        else
            return false;
        if(*flag) return false;
        *flag = true;
    }
    /* Reject unfamiliar/duplicate risks; preserve all recognized ones in
     * device order. The display flags are not an authorization payload. */
    return removed == (plan->action == APP_UNINSTALL) &&
           cJSON_PrintPreallocated(list, plan->accept, sizeof(plan->accept), false);
}

static package_error_t preflight(app_catalog_t * catalog, struct deploy_worker * work, const cJSON * result)
{
    package_plan_t * plan = &work->plan;
    package_plan_t selected;
    if(!candidate(catalog, work->index, plan->action, &selected) || !same(plan, &selected) ||
       strcmp(text(result, "app"), plan->id) || strcmp(text(result, "pick"), plan->pick) ||
       strcmp(text(result, "version"), plan->version) || strcmp(text(result, "current"), plan->current) ||
       !source(result) || strcmp(text(result, "source"), plan->source))
        return PKG_ERR_CHANGED;
    if(!runtime(text(result, "core"))) return PKG_ERR_RUNTIME;
    const cJSON * required = get(result, "required");
    if(!sha(text(result, "token")) || !sha(text(result, "sha256")) || !cJSON_IsFalse(get(result, "install_runtime")) ||
       !cJSON_IsNumber(required) || required->valuedouble != 0 || get(result, "backup_only") ||
       !risks(plan, get(result, "risks")))
        return PKG_ERR_UNSUPPORTED;
    /* Setting must remain alive to check the outcome; a separate manager
     * can perform a switch that would terminate this very UI. */
    if(plan->exit_app && !strcmp(plan->id, "setting")) return PKG_ERR_RUNNING;
    strcpy(plan->token, text(result, "token"));
    strcpy(plan->digest, text(result, "sha256"));
    catalog->plan = *plan;
    return PKG_ERR_NONE;
}

static package_error_t refusal(const char * code)
{
    if(!strcmp(code, "PLAN_CHANGED") || !strcmp(code, "NOT_INSTALLED")) return PKG_ERR_CHANGED;
    if(!strcmp(code, "DEVICE_BUSY")) return PKG_ERR_BUSY;
    if(!strcmp(code, "RESULT_UNKNOWN")) return PKG_ERR_UNKNOWN;
    if(!strcmp(code, "BAD_SELECTION") || !strcmp(code, "UPGRADE_REQUIRED")) return PKG_ERR_UNSUPPORTED;
    if(!strcmp(code, "MISSING_RUNTIME")) return PKG_ERR_RUNTIME;
    if(!strcmp(code, "NO_ORIGINAL") || !strcmp(code, "NO_ROLLBACK")) return PKG_ERR_NO_CANDIDATE;
    if(!strcmp(code, "HAS_ORIGINAL")) return PKG_ERR_CHANGED;
    if(!strcmp(code, "BAD_ORIGINAL")) return PKG_ERR_BACKUP;
    if(!strcmp(code, "APP_RUNNING")) return PKG_ERR_RUNNING;
    if(!strcmp(code, "NO_SPACE")) return PKG_ERR_SPACE;
    if(!strcmp(code, "UNTRUSTED_SOURCE")) return PKG_ERR_SIGNATURE;
    if(!strcmp(code, "TOO_MANY_PACKAGES")) return PKG_ERR_CATALOG;
    return PKG_ERR_BAD_PACKAGE;
}

static package_error_t response(app_catalog_t * catalog, struct deploy_worker * work, const cJSON * obj, int status)
{
    const cJSON *v = get(obj, "v"), *ok = get(obj, "ok"), *result = get(obj, "result");
    package_error_t invalid = work->job == PKG_APPLY ? PKG_ERR_UNKNOWN : PKG_ERR_UNSUPPORTED;
    if(!object(obj) || !cJSON_IsNumber(v) || v->valuedouble != 1) return invalid;
    if(cJSON_IsFalse(ok) && !result && *text(obj, "code")) return refusal(text(obj, "code"));
    if(status != 1 || !cJSON_IsTrue(ok) || !object(result) || get(obj, "code")) return invalid;
    if(work->job == PKG_PLAN) return preflight(catalog, work, result);
    if(work->job == PKG_APPLY) {
        const package_plan_t * plan = &work->plan;
        const char * expected       = plan->action == APP_UNINSTALL ? "removed"
                                      : plan->action == APP_RESTORE ? "restored"
                                                                    : "installed";
        return !strcmp(text(result, "token"), plan->token) && !strcmp(text(result, "version"), plan->version) &&
                       !strcmp(text(result, "verified"), expected)
                   ? PKG_ERR_NONE
                   : PKG_ERR_UNKNOWN;
    }
    bool inventory = work->job == PKG_INVENTORY;
    if(candidates(catalog, result, inventory)) return PKG_ERR_NONE;
    reset(catalog, inventory);
    return invalid;
}

void deploy_release(app_catalog_t * catalog)
{
    if(!catalog->deploy) return;
    package_release(&catalog->deploy->log);
    free(catalog->deploy);
    catalog->deploy = NULL;
}

bool deploy_start(app_catalog_t * catalog, package_job_t job, int index)
{
    if(!catalog->root || catalog->deploy || catalog->log) return false;
    struct deploy_worker * work = calloc(1, sizeof(*work));
    catalog->error              = PKG_ERR_IO;
    if(!work) return false;
    work->job   = job;
    work->index = index;
    char input[2049];
    if(job == PKG_INVENTORY || job == PKG_LIST) {
        reset(catalog, job == PKG_INVENTORY);
        catalog->plan.token[0] = 0;
        strcpy(input, job == PKG_LIST ? "{\"action\":\"list\"}" : "{\"action\":\"inventory\"}");
    } else {
        package_plan_t previous = catalog->plan;
        catalog->plan.token[0]  = 0;
        if(!candidate(catalog, index, previous.action, &work->plan)) {
            catalog->error = PKG_ERR_NO_CANDIDATE;
            goto fail;
        }
        if(job == PKG_PLAN) {
            snprintf(input, sizeof(input), "{\"action\":\"plan\",\"pick\":\"%s\"}", work->plan.pick);
        } else if(job == PKG_APPLY && same(&previous, &work->plan) && sha(previous.token) && *previous.accept) {
            work->plan = previous;
            snprintf(input, sizeof(input), "{\"action\":\"apply\",\"pick\":\"%s\",\"token\":\"%s\",\"accept\":%s}",
                     previous.pick, previous.token, previous.accept);
        } else {
            catalog->error = PKG_ERR_CHANGED;
            goto fail;
        }
    }
    char * argv[5] = {"/usr/bin/pgs-pkg"};
    int n          = 1;
    if(*catalog->root) {
        char * tool = getenv("PGS_PKG_BIN");
        argv[0]     = tool && *tool ? tool : "tools/pgs-pkg";
        argv[n++]   = "--root";
        argv[n++]   = catalog->root;
    }
    argv[n]   = "deploy";
    work->log = package_run(argv, input, job == PKG_APPLY);
    if(!work->log) goto fail;
    catalog->deploy = work;
    catalog->error  = PKG_ERR_NONE;
    return true;
fail:
    free(work);
    return false;
}

int deploy_poll(app_catalog_t * catalog, bool cancel)
{
    struct deploy_worker * work = catalog->deploy;
    if(!work) return -1;
    const char * data;
    int status = package_result(work->log, cancel, &data);
    if(!status) return 0;
    if(status == -3)
        catalog->error = PKG_ERR_UNSUPPORTED;
    else if(status < -1 || (cancel && work->job != PKG_APPLY))
        catalog->error = work->job == PKG_APPLY ? PKG_ERR_UNKNOWN : status == -2 ? PKG_ERR_TIMEOUT : PKG_ERR_IO;
    else {
        cJSON * obj    = strstr(data, "\\u0000") ? NULL : cJSON_ParseWithOpts(data, NULL, true);
        catalog->error = response(catalog, work, obj, status);
        cJSON_Delete(obj);
    }
    deploy_release(catalog);
    return catalog->error == PKG_ERR_NONE ? 1 : -1;
}
