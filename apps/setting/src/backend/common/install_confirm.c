/* Bind a single catalog/inbox selection before confirmation. The CLI owns
 * the install lock, signed input and final comparison, not this UI. */
#include "package_protocol.h"

static bool install_candidate(app_catalog_t * catalog, struct deploy_worker * work)
{
    int index             = work->index;
    package_plan_t * plan = &work->plan;
    const char *id, *current, *version, *publisher, *digest, *saved;
    if(work->job == PKG_LOCAL_PLAN || work->job == PKG_LOCAL_INSTALL) {
        if(index < 0 || index >= catalog->local_count) return false;
        const local_app_t * file = &catalog->local[index];
        if(file->status != LOCAL_READY || file->unsafe || file->conflict) return false;
        id                = file->id;
        current           = file->installed;
        version           = file->version;
        publisher         = file->source;
        digest            = file->digest;
        saved             = file->backup_current;
        plan->backup_only = file->backup_only;
        plan->downgrade   = file->older;
        strcpy(plan->pick, "install-local");
    } else {
        if(index < 0 || index >= catalog->count) return false;
        const app_record_t * app  = &catalog->items[index];
        const app_offer_t * offer = app->offer;
        if(!offer || offer->unsafe || offer->current || offer->conflict || app->removed) return false;
        id                = app->id;
        current           = app->available ? "" : app->version;
        version           = offer->version;
        publisher         = offer->source;
        digest            = offer->digest;
        saved             = offer->backup_current;
        plan->backup_only = offer->backup_only;
        plan->downgrade   = offer->older;
        strcpy(plan->pick, app->available ? "install" : "upgrade");
    }
    if(!valid_id(id) || !source_id_valid(publisher) || (*current && !packages_version(current)) ||
       !packages_version(version) || !sha(digest))
        return false;
    plan->action     = APP_UPDATE;
    plan->unofficial = strcmp(publisher, "official") != 0;
    strcpy(plan->id, id);
    strcpy(plan->current, current);
    strcpy(plan->version, version);
    strcpy(plan->source, publisher);
    strcpy(plan->digest, digest);
    strcpy(plan->backup_current, saved);
    return true;
}

static package_error_t still_current(app_catalog_t * catalog, const package_plan_t * plan)
{
    if(!catalog->inventory_ok || strcmp(catalog->probe_id, plan->id)) return PKG_ERR_CHANGED;
    const app_record_t * app = installed(catalog, plan->id);
    if(!*plan->current)
        return !app && catalog->inventory_complete && !catalog->probe_found ? PKG_ERR_NONE : PKG_ERR_CHANGED;
    if(!app || !app->inventoried || !catalog->probe_found || strcmp(app->version, plan->current) ||
       strcmp(app->active_source, plan->active_source))
        return PKG_ERR_CHANGED;
    if(app->original_error) return PKG_ERR_BACKUP;
    if(plan->backup_only &&
       (strcmp(app->original_version, plan->backup_current) || strcmp(app->original_source, plan->backup_source)))
        return PKG_ERR_CHANGED;
    return PKG_ERR_NONE;
}

bool install_request(app_catalog_t * catalog, struct deploy_worker * work, char ** argv, int n)
{
    package_plan_t previous = catalog->plan;
    catalog->plan           = (package_plan_t){0};
    catalog->error          = PKG_ERR_CHANGED;
    if(!install_candidate(catalog, work)) return false;
    package_plan_t * plan = &work->plan;
    bool local            = !strcmp(plan->pick, "install-local");
    bool apply            = writing(work->job);
    if(apply) {
        if(!sha(previous.token) || !same(&previous, plan) || strcmp(previous.digest, plan->digest) ||
           previous.backup_only != plan->backup_only || strcmp(previous.backup_current, plan->backup_current) ||
           previous.downgrade != plan->downgrade)
            return false;
        catalog->error = still_current(catalog, &previous);
        if(catalog->error) return false;
        *plan                 = previous;
        catalog->inventory_ok = false;
    }
    argv[n++] = plan->pick;
    if(local)
        argv[n++] = "--inbox";
    else {
        argv[n++] = plan->id;
        argv[n++] = "--source";
        argv[n++] = plan->source;
        argv[n++] = "--version";
        argv[n++] = plan->version;
        argv[n++] = "--offline";
    }
    argv[n++] = "--expect";
    argv[n++] = plan->digest;
    if(apply) {
        argv[n++] = "--expect-state";
        argv[n++] = plan->token;
        if(plan->unofficial) argv[n++] = "--allow-unofficial";
        if(plan->downgrade) argv[n++] = "--allow-downgrade";
    } else
        argv[n++] = "--plan";
    if(local) {
        argv[n++] = "--";
        argv[n++] = catalog->local[work->index].file;
    }
    work->log      = package_run(argv, "", apply);
    catalog->error = work->log ? PKG_ERR_NONE : PKG_ERR_IO;
    return work->log != NULL;
}

package_error_t install_response(app_catalog_t * catalog, struct deploy_worker * work, const cJSON * result)
{
    package_plan_t * plan   = &work->plan;
    bool apply              = writing(work->job);
    package_error_t invalid = apply ? PKG_ERR_UNKNOWN : PKG_ERR_UNSUPPORTED;
    const char * token      = text(result, "state_token");
    if(!sha(token) || !sha(text(result, "publisher")) || !runtime(text(result, "core")) ||
       !cJSON_IsBool(get(result, "install_runtime")) || !cJSON_IsBool(get(result, "backup_only")) ||
       !cJSON_IsBool(get(result, "older")) || !cJSON_IsString(get(result, "installed")) ||
       !cJSON_IsString(get(result, "installed_source")))
        return invalid;
    if(strcmp(text(result, "command"), plan->pick) || strcmp(text(result, "id"), plan->id) ||
       strcmp(text(result, "version"), plan->version) || strcmp(text(result, "source"), plan->source) ||
       strcmp(text(result, "sha256"), plan->digest) || strcmp(text(result, "installed"), plan->current) ||
       cJSON_IsTrue(get(result, "older")) != plan->downgrade ||
       cJSON_IsTrue(get(result, "backup_only")) != plan->backup_only ||
       (plan->backup_only && (!cJSON_IsString(get(result, "backup_current")) ||
                              strcmp(text(result, "backup_current"), plan->backup_current))))
        return apply ? PKG_ERR_UNKNOWN : PKG_ERR_CHANGED;
    if(apply)
        return !strcmp(text(result, "installed_source"), plan->active_source) &&
                       !strcmp(text(result, "publisher"), plan->publisher) &&
                       cJSON_IsTrue(get(result, "install_runtime")) == plan->install_runtime &&
                       !strcmp(token, plan->token) &&
                       !strcmp(text(result, "verified"), plan->backup_only ? "backed_up" : "installed")
                   ? PKG_ERR_NONE
                   : PKG_ERR_UNKNOWN;
    const char * active = text(result, "installed_source");
    if(get(result, "verified") || (*plan->current ? !source_id_valid(active) : *active != 0)) return invalid;
    if(plan->backup_only) {
        const cJSON * original = get(result, "original");
        if(*plan->backup_current) {
            if(!object(original) || !source(original) || strcmp(text(original, "version"), plan->backup_current))
                return invalid;
            strcpy(plan->backup_source, text(original, "source"));
        } else if(!cJSON_IsNull(original))
            return invalid;
    }
    const cJSON *list = get(result, "risks"), *risk;
    bool unofficial = false, downgrade = false, replace = false;
    if(!cJSON_IsArray(list)) return invalid;
    cJSON_ArrayForEach(risk, list)
    {
        if(!cJSON_IsString(risk)) return invalid;
        if(!strcmp(risk->valuestring, "unofficial") && !unofficial)
            unofficial = true;
        else if(!strcmp(risk->valuestring, "downgrade") && !downgrade)
            downgrade = true;
        else if(!strcmp(risk->valuestring, "replace_release") && !replace)
            replace = true;
        else if(!strcmp(risk->valuestring, "replace_previous") && !plan->backup_only && !plan->replace_previous)
            plan->replace_previous = true;
        else
            return invalid;
    }
    if(unofficial != plan->unofficial || downgrade != plan->downgrade || replace != (*plan->backup_current != 0))
        return invalid;
    strcpy(plan->active_source, active);
    strcpy(plan->publisher, text(result, "publisher"));
    plan->install_runtime = cJSON_IsTrue(get(result, "install_runtime"));
    strcpy(plan->token, token);
    catalog->plan = *plan;
    return PKG_ERR_NONE;
}
