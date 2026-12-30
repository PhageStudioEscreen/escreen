#include "settings_model.h"
#include <stdio.h>
#include <string.h>

enum { APP_RESULT_MS = 1500 };

const app_operation_t app_operations[APP_ACTION_COUNT] = {
    [APP_UPDATE]    = {"更新",
                       "更新完成",
                       3,
                       {{"下载", "正在下载更新", 1600}, {"校验", "正在校验安装包", 800}, {"安装", "正在安装更新", 1200}}},
    [APP_ROLLBACK]  = {"回滚", "回滚完成", 1, {{"回滚", "正在还原上一版本", 900}}},
    [APP_RESTORE]   = {"恢复正式版", "已恢复正式版", 1, {{"恢复", "正在恢复本机正式版", 0}}},
    [APP_UNINSTALL] = {"卸载", "卸载完成", 1, {{"卸载", "正在卸载应用", 0}}},
    [APP_CLEAR_DATA] = {"清除数据", "用户配置已清除", 1, {{"清除数据", "正在清除用户配置", 1600}}},
};

static bool package_tick(settings_model_t * m)
{
    settings_apps_t * s            = &m->apps;
    const apps_backend_t * backend = m->backend->apps;
    int result                     = backend->poll(&s->catalog, s->cancelling);
    if(!result) return false;
    package_job_t job    = s->job;
    bool cancelled       = s->cancelling;
    const char * failure = apps_error(s->catalog.error);
    s->job               = PKG_IDLE;
    s->cancelling        = false;
    if(job == PKG_CACHE_SCAN || job == PKG_CLEAN) {
        s->source_notice = result < 0 ? failure : job == PKG_CLEAN ? "清理完成" : NULL;
        return true;
    }
    if(job == PKG_REMOVE || job == PKG_RENAME) {
        bool ok = result > 0 && apps_reload(m);
        if(ok) {
            s->screen        = APPS_SOURCES;
            s->source_index  = 0;
            s->source_notice = job == PKG_REMOVE ? "已删除软件源" : "已重命名";
        } else
            s->source_notice = failure;
        return true;
    }
    if(job == PKG_LOCAL_SCAN) {
        s->source_notice = cancelled                 ? "已取消"
                           : result < 0              ? failure
                           : !s->catalog.local_count ? "没有本地安装包"
                                                     : NULL;
        if(cancelled) s->screen = APPS_HOME;
        return true;
    }
    if(job == PKG_GITHUB_CHECK) {
        if(!cancelled && result > 0) {
            s->screen  = APPS_TRUST;
            s->confirm = APP_CANCEL;
        } else
            s->source_notice = cancelled ? "已取消" : failure;
        return true;
    }
    if(job == PKG_GITHUB_ADD) {
        bool ok          = result > 0 && apps_reload(m);
        s->source_index  = 0;
        s->source_notice = ok ? "已保存自定义软件源" : failure;
        return true;
    }
    if(job == PKG_REFRESH || job == PKG_TOGGLE) {
        bool ok          = apps_reload(m) && result > 0;
        s->source_notice = cancelled                    ? "已取消"
                           : !ok                        ? failure
                           : s->catalog.partial_refresh ? "部分软件源刷新失败"
                           : job == PKG_REFRESH         ? "清单已刷新"
                                                        : "软件源已更改";
        return true;
    }
    apps_package_result(m, job, result, cancelled);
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
    if(s->catalog.root && s->action != APP_CLEAR_DATA) {
        apps_open_list(s, false);
        s->source_notice = apps_error(PKG_ERR_UNKNOWN);
        return true;
    }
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
