/* Drive real controller events against the disposable CLI in test_package_ui.py. */
#include "settings_model.h"
#include "backend/common/packages.h"
#include "pgs_paths.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static settings_model_t model;
static settings_apps_t * const s = &model.apps;

static void key(settings_key_t key)
{
    assert(settings_input(&model, key));
}

static void tap(int id)
{
    assert(settings_select(&model, id));
    key(NAV_ENTER);
}

static void finish(void)
{
    for(int i = 0; i < 3000 && s->job != PKG_IDLE; i++) {
        assert(!settings_select(&model, APP_PROCEED));
        settings_tick(&model, 5);
        usleep(5000);
    }
    assert(s->job == PKG_IDLE);
}

static void inspect(void)
{
    assert(s->screen == APPS_LIST);
    tap(APP_ROW_BASE);
    assert(s->job == PKG_INVENTORY);
    finish();
    assert(s->screen == APPS_DETAIL);
}

static void confirm(void)
{
    tap(APP_UNINSTALL);
    assert(s->job == PKG_PLAN);
    finish();
    assert(s->screen == APPS_CONFIRM && s->confirm == APP_CANCEL);
    assert(s->catalog.plan.exit_app && s->catalog.plan.unofficial && s->catalog.plan.system);
}

static void check_write(const char * mode)
{
    inspect();
    assert(!apps_action_enabled(&model, APP_RESTORE) && !apps_action_enabled(&model, APP_ROLLBACK));
    confirm();
    key(NAV_ENTER);
    assert(s->screen == APPS_DETAIL && s->action == APP_UNINSTALL && !*s->catalog.plan.token);
    confirm();
    key(NAV_RIGHT);
    key(NAV_ENTER);
    assert(s->job == PKG_APPLY && !apps_job_cancellable(s));
    key(NAV_ENTER);
    key(NAV_BACK);
    assert(s->job == PKG_APPLY);
    finish();
    assert(s->screen == APPS_LIST && s->source_notice);
    if(!strcmp(mode, "removed")) {
        assert(!s->count && !apps_selected(s) && strstr(s->source_notice, "保留"));
    } else {
        package_error_t error = !strcmp(mode, "stale") ? PKG_ERR_CHANGED : PKG_ERR_UNKNOWN;
        assert(!strcmp(s->source_notice, apps_error(error)));
    }
}

static void check_old(void)
{
    assert(!s->catalog.inventory_ok && s->catalog.error == PKG_ERR_UNSUPPORTED);
    assert(!apps_action_enabled(&model, APP_UNINSTALL) && !apps_action_enabled(&model, APP_ROLLBACK));
    tap(APP_UPDATE);
    key(NAV_ENTER);
    assert(s->screen == APPS_VERSIONS && apps_selected(s)->offer->unsafe && s->source_notice);
    key(NAV_BACK);
    key(NAV_BACK);
    key(NAV_BACK);
    tap(HOME_LOCAL);
    finish();
    assert(s->catalog.local_count == 1 && s->catalog.local[0].unsafe);
    tap(0);
    assert(s->screen == APPS_LOCAL && s->source_notice);
}

static void check_source(void)
{
    tap(HOME_SOURCES);
    tap(s->catalog.source_count + 1);
    assert(s->screen == APPS_GITHUB);
    strcpy(s->catalog.project, "lab/demo");
    key(NAV_ENTER);
    finish();
    assert(s->screen == APPS_TRUST && s->confirm == APP_CANCEL && strlen(s->catalog.fingerprint) == 64);
    key(NAV_ENTER);
    assert(s->screen == APPS_GITHUB && !s->job);
    key(NAV_ENTER);
    finish();
    tap(APP_PROCEED);
    finish();
    assert(s->screen == APPS_SOURCES && s->source_notice);
}

static void check_install(const char * mode)
{
    bool local = !strncmp(mode, "local-", 6);
    if(local) {
        tap(HOME_LOCAL);
        finish();
        assert(s->screen == APPS_LOCAL);
    } else {
        tap(HOME_INSTALLED);
        inspect();
        tap(APP_UPDATE);
        assert(s->screen == APPS_VERSIONS);
    }
    for(int i = 0; i < 2; i++) {
        tap(0);
        assert(s->job == (local ? PKG_LOCAL_PLAN : PKG_INSTALL_PLAN) && apps_job_cancellable(s));
        finish();
        if(!strcmp(mode, "local-old") || !strcmp(mode, "local-token") || !strcmp(mode, "local-risk") ||
           !strcmp(mode, "local-untrusted")) {
            package_error_t error = !strcmp(mode, "local-untrusted") ? PKG_ERR_UNTRUSTED : PKG_ERR_UNSUPPORTED;
            assert(s->screen == APPS_LOCAL && !*s->catalog.plan.token && s->source_notice &&
                   !strcmp(s->source_notice, apps_error(error)));
            return;
        }
        assert(s->screen == (local ? APPS_LOCAL_CONFIRM : APPS_CONFIRM));
        assert(s->confirm == APP_CANCEL && *s->catalog.plan.token && s->catalog.plan.backup_only);
        assert(strlen(s->catalog.plan.publisher) == 64 && !developer_lookup(s->catalog.plan.publisher));
        assert(strstr(developer_badge(developer_lookup(s->catalog.plan.publisher)), "第三方开发者"));
        if(!i) {
            key(NAV_ENTER);
            assert(!*s->catalog.plan.token && s->screen == (local ? APPS_LOCAL : APPS_VERSIONS));
        }
    }
    tap(APP_PROCEED);
    assert(s->job == (local ? PKG_INVENTORY : PKG_DOWNLOAD));
    key(NAV_ENTER);
    finish();
    if(strstr(mode, "-ok")) {
        assert(s->screen == APPS_DONE && s->backup_saved && !s->local_installed);
    } else {
        package_error_t error = strstr(mode, "-stale") ? PKG_ERR_CHANGED : PKG_ERR_UNKNOWN;
        assert(s->screen == APPS_LIST && s->source_notice && !strcmp(s->source_notice, apps_error(error)));
    }
    assert(!*s->catalog.plan.token);
}

int main(int argc, char ** argv)
{
    assert(developer_lookup(developer_registry[0].fingerprint) == developer_registry);
    assert(strstr(developer_badge(developer_registry), "官方开发者"));
    assert(!developer_lookup("official") && !developer_source("Egahp") && !developer_source(""));
    assert(argc == 2 && getenv("PGS_PKG_ROOT") && strcmp(getenv("PGS_PKG_ROOT"), "/"));
    assert(packages_version("0.1.10-dev") && packages_version("1.2.3") && !packages_version("1.02.3") &&
           !packages_version("1.2") && !packages_version("1.2.3-dev-dev") && !packages_version("1.2.3333333333"));
    const char * mode = argv[1];
    settings_init(&model);
    assert(apps_load(&model, pgs_share_dir()) && s->catalog.root && *s->catalog.root);
    int i = 0;
    while(i < HOME_COUNT && settings_home[i] != PAGE_APPS) i++;
    tap(i);
    if(!strncmp(mode, "local-", 6) || !strncmp(mode, "source-", 7)) {
        check_install(mode);
    } else if(!strcmp(mode, "source")) {
        check_source();
    } else if(!strcmp(mode, "timeout") || !strcmp(mode, "space")) {
        tap(HOME_SOURCES);
        tap(0);
        finish();
        assert(!strcmp(s->source_notice, apps_error(!strcmp(mode, "timeout") ? PKG_ERR_TIMEOUT : PKG_ERR_SPACE)));
    } else {
        tap(HOME_INSTALLED);
        if(!strcmp(mode, "cancel")) {
            tap(APP_ROW_BASE);
            key(NAV_BACK);
            finish();
            assert(s->screen == APPS_LIST && s->selected == 0);
        } else if(!strcmp(mode, "old") || !strcmp(mode, "busy") || !strcmp(mode, "self")) {
            inspect();
            assert(!apps_action_enabled(&model, APP_UNINSTALL));
            if(!strcmp(mode, "old")) check_old();
            if(!strcmp(mode, "busy")) assert(s->catalog.error == PKG_ERR_BUSY);
        } else
            check_write(mode);
    }
    apps_release(&model);
    return 0;
}
