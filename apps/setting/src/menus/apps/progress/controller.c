#include "settings_model.h"
#include <stdio.h>
#include <string.h>

enum { APP_RESULT_MS = 1500 };

const app_operation_t app_operations[APP_ACTION_COUNT] = {
    [APP_UPDATE]   = {"更新",
                      "更新完成",
                      3,
                      {{"下载", "正在下载更新", 1600}, {"校验", "正在校验安装包", 800}, {"安装", "正在安装更新", 1200}}},
    [APP_ROLLBACK] = {"回滚", "回滚完成", 1, {{"回滚", "正在还原上一版本", 900}}},
    [APP_UNINSTALL] = {"卸载", "卸载完成", 2, {{"卸载", "正在卸载应用", 1200}, {"清理", "正在清理用户数据", 900}}},
    [APP_CLEAR_DATA] = {"清除数据", "用户配置已清除", 1, {{"清除数据", "正在清除用户配置", 1600}}},
};

static bool package_tick(settings_model_t * m)
{
    settings_apps_t * s            = &m->apps;
    const apps_backend_t * backend = m->backend->apps;
    int result                     = backend->poll(&s->catalog, s->cancelling);
    if(!result) return false;
    package_job_t job = s->job;
    bool cancelled    = s->cancelling;
    s->job            = PKG_IDLE;
    s->cancelling     = false;
    if(job == PKG_CACHE_SCAN || job == PKG_CLEAN) {
        s->source_notice = result < 0 ? "操作失败，请重试" : job == PKG_CLEAN ? "清理完成" : NULL;
        return true;
    }
    if(job == PKG_REMOVE || job == PKG_RENAME) {
        bool ok = result > 0 && apps_reload(m);
        if(ok) {
            s->screen        = APPS_SOURCES;
            s->source_index  = 0;
            s->source_notice = job == PKG_REMOVE ? "已删除软件源" : "已重命名";
        } else
            s->source_notice = "操作失败，请检查后重试";
        return true;
    }
    if(job == PKG_LOCAL_SCAN) {
        s->source_notice = cancelled ? "已取消" : result < 0 ? "读取本地包失败" : NULL;
        if(cancelled) s->screen = APPS_HOME;
        return true;
    }
    if(job == PKG_GITHUB_CHECK) {
        if(!cancelled && result > 0) {
            s->screen  = APPS_TRUST;
            s->confirm = APP_CANCEL;
        } else
            s->source_notice = cancelled ? "已取消" : "请检查项目地址、发布文件或签名";
        return true;
    }
    if(job == PKG_GITHUB_ADD) {
        bool ok          = result > 0 && apps_reload(m);
        s->source_index  = 0;
        s->source_notice = ok ? "已保存自定义软件源" : "保存失败，请重新核对";
        return true;
    }
    if(job == PKG_LOCAL_INSTALL) {
        local_app_t * local = &s->catalog.local[s->local_index];
        char id[101];
        strcpy(id, local->id);
        if(result < 0 || !apps_reload(m)) {
            s->source_notice = "安装失败，请按 R 重新扫描";
            return true;
        }
        apps_open_list(s, false);
        for(int i = 0; i < s->catalog.count; i++) {
            app_record_t * app = &s->catalog.items[i];
            if(!app->available && !strcmp(app->id, id)) {
                settings_select(m, APP_ROW_BASE + i);
                settings_input(m, NAV_ENTER);
                s->local_installed = true;
                break;
            }
        }
        return true;
    }
    if(job == PKG_REFRESH || job == PKG_TOGGLE) {
        bool ok          = apps_reload(m) && result > 0;
        s->source_notice = cancelled                    ? "已取消"
                           : !ok                        ? "操作失败，请重试"
                           : s->catalog.partial_refresh ? "部分软件源刷新失败"
                           : job == PKG_REFRESH         ? "清单已刷新"
                                                        : "软件源已更改";
        return true;
    }
    const app_record_t * old = apps_selected(s);
    if(!old || old->removed || (job != PKG_ROLLBACK && !old->offer)) {
        apps_open_list(s, false);
        s->source_notice = "应用已变化，请重新检查版本";
        return true;
    }
    if(cancelled || (result < 0 && job != PKG_ROLLBACK) || (job == PKG_DOWNLOAD && s->download_only)) {
        s->screen        = APPS_VERSIONS;
        s->source_notice = cancelled ? "已取消" : result < 0 ? "操作失败，请重试" : "已下载到缓存";
        if(!cancelled && result > 0 && job == PKG_DOWNLOAD) old->offer->cached = true;
        s->download_only = false;
        return true;
    }
    if(result > 0 && job == PKG_DOWNLOAD && backend->start(&s->catalog, PKG_INSTALL, s->selected)) {
        s->job   = PKG_INSTALL;
        s->stage = 2;
        return true;
    }
    if(job == PKG_ROLLBACK || (result > 0 && job == PKG_INSTALL)) {
        /* Reload releases the old catalog, including the chosen version. */
        char id[101], version[33], from[33] = {0};
        strcpy(id, old->id);
        if(job == PKG_ROLLBACK) snprintf(from, sizeof(from), "%s", old->version);
        strcpy(version, job == PKG_ROLLBACK ? old->rollback_version : old->offer->version);
        if(apps_reload(m)) {
            app_record_t * app = s->selected < 0 ? NULL : &s->catalog.items[s->selected];
            bool changed       = !app || strcmp(app->id, id);
            if(!changed && job == PKG_ROLLBACK) {
                changed = app->available ||
                          (result < 0 && (strcmp(app->version, from) || strcmp(app->rollback_version, version)));
            }
            if(changed) {
                apps_open_list(s, false);
                s->source_notice = "应用已变化，请重新检查版本";
                return true;
            }
            if(!app->available && backend->measure) backend->measure(app);
            if(result > 0 && !app->available && !strcmp(app->version, version)) {
                apps_open_list(s, false);
                s->stage  = app_operations[s->action].count;
                s->screen = APPS_DONE;
                return true;
            }
        }
        if(job == PKG_ROLLBACK) {
            s->failed_action = APP_ROLLBACK;
            m->write_failed  = true;
            apps_return(m);
            return true;
        }
    }
    if(apps_selected(s) && apps_selected(s)->offer_count) {
        s->screen        = APPS_VERSIONS;
        s->version_index = 0;
        s->source_notice = "安装失败，请重新检查清单";
    } else {
        apps_open_list(s, false);
    }
    return true;
}

bool apps_tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_apps_t * s = &m->apps;
    if(s->job != PKG_IDLE) return package_tick(m);
    if(s->screen == APPS_DONE) {
        if(elapsed_ms < APP_RESULT_MS - s->elapsed_ms) {
            s->elapsed_ms += elapsed_ms;
            return false;
        }
        apps_return(m);
        return true;
    }
    if(s->screen != APPS_RUNNING) return false;
    const app_operation_t * op = &app_operations[s->action];
    bool changed               = false;
    while(s->stage < op->count) {
        uint32_t remaining = op->stages[s->stage].ms - s->elapsed_ms;
        if(elapsed_ms < remaining) {
            s->elapsed_ms += elapsed_ms;
            return changed;
        }
        elapsed_ms -= remaining;
        s->elapsed_ms = 0;
        s->stage++;
        changed = true;
    }
    /* No side effects until the last stage. A delayed frame commits only once.
     * A failed reset can invalidate a button if its file disappeared. */
    if(!apps_action_enabled(m, s->action) || !m->backend->apps->apply(&s->catalog.items[s->selected], s->action)) {
        s->failed_action = s->action;
        apps_return(m);
        m->write_failed = true;
        return true;
    }
    apps_recount(s);
    s->screen = APPS_DONE;
    return true;
}
