#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "developers.h"

typedef enum { APP_UPDATE, APP_ROLLBACK, APP_RESTORE, APP_UNINSTALL, APP_CLEAR_DATA, APP_ACTION_COUNT } app_action_t;
typedef enum {
    PKG_IDLE,
    PKG_REFRESH,
    PKG_TOGGLE,
    PKG_DOWNLOAD,
    PKG_INSTALL_PLAN,
    PKG_LOCAL_PLAN,
    PKG_INSTALL,
    PKG_INVENTORY,
    PKG_LIST,
    PKG_PLAN,
    PKG_APPLY,
    PKG_GITHUB_CHECK,
    PKG_GITHUB_ADD,
    PKG_LOCAL_SCAN,
    PKG_LOCAL_INSTALL,
    PKG_RENAME,
    PKG_REMOVE,
    PKG_CACHE_SCAN,
    PKG_CLEAN
} package_job_t;

typedef enum {
    PKG_ERR_NONE,
    PKG_ERR_UNSUPPORTED,
    PKG_ERR_CHANGED,
    PKG_ERR_BUSY,
    PKG_ERR_UNKNOWN,
    PKG_ERR_BAD_PACKAGE,
    PKG_ERR_RUNTIME,
    PKG_ERR_NO_CANDIDATE,
    PKG_ERR_BACKUP,
    PKG_ERR_RUNNING,
    PKG_ERR_SPACE,
    PKG_ERR_NETWORK,
    PKG_ERR_TIMEOUT,
    PKG_ERR_SIGNATURE,
    PKG_ERR_UNTRUSTED,
    PKG_ERR_CATALOG,
    PKG_ERR_IO
} package_error_t;

/* Bound to a single device preflight; never reconstruct the risks at confirmation. */
typedef struct
{
    app_action_t action;
    char id[101], pick[128], token[65], current[33], version[33], source[65], digest[65], accept[512];
    bool exit_app, system, unofficial, downgrade;
    bool backup_only, replace_previous, install_runtime;
    char backup_current[33], backup_source[65], active_source[65];
    char publisher[65];
} package_plan_t;

typedef enum { LOCAL_INVALID, LOCAL_READY, LOCAL_OLD, LOCAL_MISSING_LIB } local_status_t;
typedef struct
{
    char file[256], name[513], id[101], source[65], version[33], digest[65];
    local_status_t status;
    bool upgrade, older, backup_only, unsafe, conflict;
    char installed[33], backup_current[33];
} local_app_t;

typedef struct
{
    char id[65], label[65], project[256];
    const developer_t * developer;
    bool enabled;
} app_source_t;

typedef struct
{
    char version[33], source[65], digest[65];
    uint64_t download_kib, size_kib;
    bool cached, current, older, update, backup_only, unsafe, conflict;
    char backup_current[33];
} app_offer_t;

/* The provider owns all slots and strings until catalog release. Sizes are in KiB. */
typedef struct
{
    char *id, *name, *version, *icon_path, *share, *config_path;
    const char * update_version;
    char rollback_version[33], rollback_source[65], original_version[33], original_source[65], active_source[65];
    char uninstall_pick[128], restore_pick[128], rollback_pick[128];
    bool inventoried, original_error, system;
    app_offer_t *offers, *offer;
    int offer_count;
    char origin[65], origin_label[65], origin_digest[65];
    char signer[65];
    bool offline, backup_available;
    uint64_t size_kib, data_kib;
    int order;
    bool source, size_unknown, data_unknown, can_clear_config, removed, available;
} app_record_t;

typedef struct
{
    app_record_t * items;
    int count;
    char * root;
    app_source_t sources[16];
    int source_count;
    struct deploy_worker * deploy;
    struct package_log * log;
    package_error_t error;
    package_plan_t plan;
    char probe_id[101];
    bool inventory_complete, inventory_ok, probe_found, has_catalog;
    bool partial_refresh;
    package_job_t worker;
    char project[256], publisher[65], fingerprint[65], replace[65], alias[65];
    uint64_t cache_bytes[5];
    int cache_count[5];
    local_app_t * local;
    int local_count;
} app_catalog_t;

typedef struct
{
    bool (*load)(app_catalog_t * catalog, const char * share);
    void (*release)(app_catalog_t * catalog);
    void (*measure)(app_record_t * app);
    /* Commit a local action, or run an isolated package worker without blocking LVGL. */
    bool (*apply)(app_record_t * app, app_action_t action);
    bool (*start)(app_catalog_t * catalog, package_job_t job, int index);
    int (*poll)(app_catalog_t * catalog, bool cancel); /* 0 pending, 1 success, -1 failed */
} apps_backend_t;
