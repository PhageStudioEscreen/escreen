#pragma once

#include "core/page.h"

enum { APPS_VISIBLE = 5, APP_CANCEL = APP_ACTION_COUNT, APP_PROCEED, APP_DOWNLOAD_ONLY, APP_ROW_BASE };
typedef enum {
    APPS_HOME,
    APPS_LIST,
    APPS_VERSIONS,
    APPS_SOURCE_DETAIL,
    APPS_RENAME,
    APPS_REMOVE,
    APPS_CACHE,
    APPS_CLEAN,
    APPS_DETAIL,
    APPS_CONFIRM,
    APPS_RUNNING,
    APPS_DONE,
    APPS_SOURCES,
    APPS_GITHUB,
    APPS_TRUST,
    APPS_LOCAL,
    APPS_LOCAL_CONFIRM
} apps_screen_t;

typedef struct
{
    const char * label;
    const char * message;
    uint32_t ms;
} app_stage_t;

typedef struct
{
    const char * name;
    const char * result;
    unsigned count;
    app_stage_t stages[3];
} app_operation_t;

typedef struct
{
    app_catalog_t catalog;
    apps_screen_t screen;
    int selected, top, count, updates, available, source_index, local_index;
    bool local_installed, browsing_new, download_only, toggle_source;
    int home_index, version_index, source_action, cache_index;
    char previous_id[2][101];
    package_job_t job;
    bool cancelling, installing;
    const char * source_notice;
    bool load_failed;
    app_action_t action, failed_action;
    int confirm;
    unsigned stage;
    uint32_t elapsed_ms;
    uint64_t released_kib;
} settings_apps_t;

enum { HOME_INSTALLED, HOME_AVAILABLE, HOME_CACHE, HOME_LOCAL, HOME_SOURCES, APP_HOME_COUNT };
enum { SOURCE_TOGGLE_BASE = 100 };
enum { SOURCE_SWITCH, SOURCE_RENAME, SOURCE_EDIT, SOURCE_REMOVE, SOURCE_ACTIONS };
int apps_list_count(const settings_apps_t * s);
bool apps_matches(const settings_apps_t * s, int i);
void apps_open_list(settings_apps_t * s, bool available);
const char * apps_record_source(const app_catalog_t * catalog, const app_record_t * app);
const char * apps_source_name(const app_catalog_t * catalog, const char * id);
void apps_start_job(settings_model_t * m, package_job_t job, int index);
bool apps_manage_input(settings_model_t * m, settings_key_t key);
extern const app_operation_t app_operations[APP_ACTION_COUNT];
bool apps_load(settings_model_t * m, const char * share);
void apps_release(settings_model_t * m);
const app_record_t * apps_selected(const settings_apps_t * s);
bool apps_action_enabled(const settings_model_t * m, int action);
void apps_scroll(settings_apps_t * s, int rows);
void apps_recount(settings_apps_t * s);
void apps_return(settings_model_t * m);
bool apps_reload(settings_model_t * m);
bool apps_tick(settings_model_t * m, uint32_t elapsed_ms);
