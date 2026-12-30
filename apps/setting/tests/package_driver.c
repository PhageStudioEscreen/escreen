/* Exercise the actual Setting package backend, not a test implementation of deploy.
 * The Python fixture owns a disposable root and independently checks its contents. */
#include "backend/common/packages.h"
#include "pgs_paths.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const apps_backend_t * const backend = &platform_apps_backend;
static app_catalog_t catalog;
static const char *command, *id, *target, *previous;

static bool mode(const char * name)
{
    return !strcmp(command, name);
}

static int run(package_job_t job)
{
    assert(backend->start(&catalog, job, 0));
    int result;
    while(!(result = backend->poll(&catalog, false))) usleep(5000);
    if(result < 0) fprintf(stderr, "Setting job %d: error %d\n", job, catalog.error);
    return result;
}

static app_record_t * find(void)
{
    for(int i = 0; i < catalog.count; i++)
        if(!strcmp(catalog.items[i].id, id)) {
            /* The fixture has one ID. Never run a job on an unrelated row. */
            assert(i == 0);
            return &catalog.items[i];
        }
    return NULL;
}

static void load(void)
{
    backend->release(&catalog);
    assert(backend->load(&catalog, pgs_share_dir()));
    assert(catalog.root && catalog.root[0] && !strcmp(catalog.root, getenv("PGS_PKG_ROOT")));
    strcpy(catalog.probe_id, id);
}

static void readback(const char * active, const char * source, bool backup)
{
    load();
    assert(run(PKG_INVENTORY) > 0 && catalog.inventory_complete);
    const app_record_t * app = find();
    if(!active) {
        assert(!catalog.probe_found && (!app || app->available));
        return;
    }
    assert(catalog.probe_found && app && app->inventoried && !strcmp(app->version, active));
    if(backup) {
        assert(!strcmp(app->original_version, target) && !strcmp(app->original_source, source));
        assert(*app->restore_pick && !*app->uninstall_pick);
    } else
        assert(!strcmp(app->active_source, source));
}

static void interleave(void)
{
    puts("planned");
    fflush(stdout);
    assert(getchar() == 'y');
}

static void install(void)
{
    /* "-" is an ordinary install. Empty is the first backup, otherwise the old release. */
    bool backup       = strcmp(previous, "-") != 0;
    bool catalog_path = mode("catalog") || mode("stale-offer") || mode("race-source") || mode("download");
    if(catalog_path) {
        assert(run(PKG_REFRESH) > 0);
        load();
    } else {
        assert(run(PKG_LOCAL_SCAN) > 0 && catalog.local_count == 1);
        const local_app_t * file = catalog.local;
        if(mode("no-lib") || mode("invalid")) {
            assert(file->status == (mode("no-lib") ? LOCAL_MISSING_LIB : LOCAL_INVALID));
            assert(!backend->start(&catalog, PKG_LOCAL_INSTALL, 0));
            return;
        }
        assert(!strcmp(file->id, id) && !strcmp(file->version, target));
        assert(file->backup_only == backup && !strcmp(file->backup_current, backup ? previous : ""));
        if(backup) assert(!strcmp(file->installed, "0.9.0-dev"));
        if(mode("conflict")) {
            assert(file->conflict && run(PKG_INVENTORY) > 0);
            assert(!backend->start(&catalog, PKG_LOCAL_INSTALL, 0) && catalog.error == PKG_ERR_CHANGED);
            return;
        }
        assert(file->status == LOCAL_READY && !file->unsafe && file->older == mode("downgrade"));
    }
    app_record_t * app = find();
    if(catalog_path) {
        assert(app && app->offer_count == 1);
        const app_offer_t * offer = app->offer;
        assert(offer && !strcmp(offer->version, target) && !offer->current && !offer->unsafe);
        assert(offer->backup_only == backup && !strcmp(offer->backup_current, backup ? previous : ""));
        assert(!offer->older && offer->update == (backup && *previous));
        assert(run(PKG_INSTALL_PLAN) > 0);
        assert(run(PKG_INVENTORY) > 0 && run(PKG_DOWNLOAD) > 0);
        if(mode("download")) return;
        if(mode("stale-offer")) {
            interleave();
            assert(run(PKG_INVENTORY) > 0);
            assert(!backend->start(&catalog, PKG_INSTALL, 0) && catalog.error == PKG_ERR_CHANGED);
            return;
        }
    } else
        assert(run(PKG_LOCAL_PLAN) > 0);
    assert(strlen(catalog.plan.token) == 64 && catalog.plan.backup_only == backup);
    assert(run(PKG_INVENTORY) > 0);
    package_job_t job = catalog_path ? PKG_INSTALL : PKG_LOCAL_INSTALL;
    if(mode("race-local") || mode("race-source")) {
        interleave();
        assert(run(job) < 0 && catalog.error == PKG_ERR_CHANGED);
        assert(!*catalog.plan.token && !backend->start(&catalog, job, 0));
        return;
    }
    assert(run(job) > 0);
    assert(!*catalog.plan.token && !backend->start(&catalog, job, 0));
    readback(backup ? "0.9.0-dev" : target, "lab", backup);
}

static void deploy(void)
{
    if(mode("signature")) {
        assert(run(PKG_REFRESH) < 0 && catalog.error == PKG_ERR_SIGNATURE);
        return;
    }
    if(mode("busy")) {
        assert(run(PKG_INVENTORY) < 0 && catalog.error == PKG_ERR_BUSY);
        return;
    }
    assert(run(PKG_INVENTORY) > 0 && run(PKG_LIST) > 0);
    const app_record_t * app = find();
    assert(app && app->inventoried);
    if(mode("restore") || mode("bad-original")) {
        assert(*app->restore_pick && !*app->uninstall_pick);
        catalog.plan.action = APP_UNINSTALL;
        assert(!backend->start(&catalog, PKG_PLAN, 0));
        if(!strcmp(previous, "protected")) {
            assert(!*app->rollback_pick);
            catalog.plan.action = APP_ROLLBACK;
            assert(!backend->start(&catalog, PKG_PLAN, 0));
        }
        catalog.plan.action = APP_RESTORE;
    } else if(mode("rollback") || mode("bad-runtime") || mode("wrong-id")) {
        assert(*app->rollback_pick && !strcmp(app->rollback_version, target));
        catalog.plan.action = APP_ROLLBACK;
    } else {
        assert(mode("cancel") || mode("stale") || mode("uninstall"));
        assert(*app->uninstall_pick && !*app->restore_pick);
        catalog.plan.action = APP_RESTORE;
        assert(!backend->start(&catalog, PKG_PLAN, 0));
        catalog.plan.action = APP_UNINSTALL;
    }
    if(mode("bad-runtime") || mode("bad-original") || mode("wrong-id")) {
        package_error_t expected = mode("bad-runtime") ? PKG_ERR_RUNTIME
                                   : mode("wrong-id")  ? PKG_ERR_BAD_PACKAGE
                                                       : PKG_ERR_BACKUP;
        assert(run(PKG_PLAN) < 0 && catalog.error == expected);
        assert(!backend->start(&catalog, PKG_APPLY, 0));
        return;
    }
    assert(run(PKG_PLAN) > 0);
    assert(!strcmp(catalog.plan.id, id) && !strcmp(catalog.plan.current, app->version));
    assert(!strcmp(catalog.plan.version, target) && catalog.plan.unofficial);
    assert(strlen(catalog.plan.token) == 64 && strlen(catalog.plan.digest) == 64);
    if(mode("cancel")) return;
    if(mode("stale")) {
        interleave();
        assert(run(PKG_APPLY) < 0 && catalog.error == PKG_ERR_CHANGED);
        assert(!backend->start(&catalog, PKG_APPLY, 0));
        return;
    }
    char source[65];
    strcpy(source, catalog.plan.source);
    assert(run(PKG_APPLY) > 0);
    assert(!*catalog.plan.token && !backend->start(&catalog, PKG_APPLY, 0));
    readback(mode("uninstall") ? NULL : target, source, false);
}

int main(int argc, char ** argv)
{
    assert(argc == 5 && strlen(argv[1]) < sizeof(catalog.probe_id));
    const char * root = getenv("PGS_PKG_ROOT");
    char marker[PGS_PATH_MAX];
    assert(root && *root == '/' && strcmp(root, "/") && pgs_path_join(marker, root, ".setting-package-test"));
    assert(!access(marker, F_OK));
    id       = argv[1];
    command  = argv[2];
    target   = argv[3];
    previous = argv[4];
    load();
    if(mode("race-local") || mode("race-source") || mode("local") || mode("catalog") || mode("stale-offer") ||
       mode("race-source") || mode("download") || mode("downgrade") || mode("invalid") || mode("no-lib") ||
       mode("conflict"))
        install();
    else
        deploy();
    backend->release(&catalog);
    return 0;
}
