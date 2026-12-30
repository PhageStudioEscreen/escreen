#pragma once
/* Private to the two machine-readable package protocols. */
#include "deploy.h"
#include "packages.h"
#include "cJSON.h"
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

static inline cJSON * get(const cJSON * obj, const char * key)
{
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}

static inline bool object(const cJSON * obj)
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

static inline const char * text(const cJSON * obj, const char * key)
{
    const cJSON * value = get(obj, key);
    return cJSON_IsString(value) ? value->valuestring : "";
}

static inline bool valid_id(const char * id)
{
    size_t n = strspn(id, id_chars);
    return n && n <= 100 && !id[n] && (*id < '0' || *id > '9') && strcmp(id, "menu");
}

static inline bool source_id_valid(const char * value)
{
    return *value && *value != '-' && strlen(value) <= 64 &&
           !value[strspn(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789-")];
}

static inline bool source(const cJSON * obj)
{
    return source_id_valid(text(obj, "source"));
}

static inline bool sha(const char * value)
{
    return strlen(value) == 64 && strspn(value, hex) == 64;
}

static inline bool runtime(const char * name)
{
    static const char prefix[] = "libpgs_core_";
    if(strncmp(name, prefix, sizeof(prefix) - 1)) return false;
    const char * key = name + sizeof(prefix) - 1;
    return strspn(key, hex) == 16 && !strncmp(key + 16, ".so.", 4) && packages_version(key + 20);
}

static inline app_record_t * installed(app_catalog_t * catalog, const char * id)
{
    for(int i = 0; i < catalog->count; i++) {
        app_record_t * app = &catalog->items[i];
        if(!app->available && !app->removed && !app->source && !strcmp(app->id, id)) return app;
    }
    return NULL;
}

static inline bool same(const package_plan_t * a, const package_plan_t * b)
{
    return a->action == b->action && a->system == b->system && !strcmp(a->id, b->id) && !strcmp(a->pick, b->pick) &&
           !strcmp(a->current, b->current) && !strcmp(a->version, b->version) && !strcmp(a->source, b->source);
}

/* Install confirmations have argv selectors, unlike deploy picks. Capture
 * stdout without sending an artificial deploy request on stdin. */
static inline bool install_job(package_job_t job)
{
    return job == PKG_LOCAL_PLAN || job == PKG_INSTALL_PLAN || job == PKG_INSTALL || job == PKG_LOCAL_INSTALL;
}

static inline bool writing(package_job_t job)
{
    return job == PKG_APPLY || job == PKG_INSTALL || job == PKG_LOCAL_INSTALL;
}

bool install_request(app_catalog_t * catalog, struct deploy_worker * work, char ** argv, int n);
package_error_t install_response(app_catalog_t * catalog, struct deploy_worker * work, const cJSON * result);
