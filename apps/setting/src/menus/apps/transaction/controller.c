#include "settings_model.h"
#include <stdio.h>
#include <string.h>

const char * apps_error(package_error_t error)
{
    switch(error) {
        case PKG_ERR_UNSUPPORTED: return "请升级设备包管理器";
        case PKG_ERR_CHANGED: return "方案已变化，请重新核对";
        case PKG_ERR_BUSY: return "设备忙，请稍后刷新";
        case PKG_ERR_UNKNOWN: return "结果不明，请核对清单，勿重复操作";
        case PKG_ERR_BAD_PACKAGE: return "包、签名或服务校验失败";
        case PKG_ERR_RUNTIME: return "配套运行库缺失或不匹配";
        case PKG_ERR_NO_CANDIDATE: return "没有可用的操作候选";
        case PKG_ERR_BACKUP: return "正式版备份异常，已停止操作";
        case PKG_ERR_RUNNING: return "应用运行中，无法安全切换";
        case PKG_ERR_SPACE: return "设备可用空间不足";
        case PKG_ERR_NETWORK: return "网络不可用，请检查连接";
        case PKG_ERR_TIMEOUT: return "连接超时";
        case PKG_ERR_UNTRUSTED: return "来源未受信任或签名无效";
        case PKG_ERR_SIGNATURE: return "签名或文件摘要验证失败";
        case PKG_ERR_CATALOG: return "软件目录不可用，请检查软件源";
        default: return "软件包服务读取失败";
    }
}

bool apps_job_cancellable(const settings_apps_t * s)
{
    return s->job == PKG_DOWNLOAD || s->job == PKG_REFRESH || s->job == PKG_LOCAL_SCAN || s->job == PKG_GITHUB_CHECK ||
           s->job == PKG_PLAN || s->job == PKG_INSTALL_PLAN || s->job == PKG_LOCAL_PLAN ||
           ((s->job == PKG_INVENTORY || s->job == PKG_LIST) && s->check != CHECK_RESULT);
}

static void list_notice(settings_apps_t * s, const char * text)
{
    apps_open_list(s, false);
    s->source_notice = text;
}

static void inventory(settings_model_t * m, app_check_t check)
{
    settings_apps_t * s = &m->apps;
    s->check            = check;
    strcpy(s->catalog.probe_id, s->target.id);
    apps_start_job(m, PKG_INVENTORY, s->selected);
    if(s->job == PKG_IDLE && check == CHECK_INSTALL) {
        s->catalog.plan = (package_plan_t){0};
        s->screen       = s->target.local ? APPS_LOCAL : APPS_VERSIONS;
    }
    if(s->job == PKG_IDLE && check == CHECK_RESULT) list_notice(s, apps_error(PKG_ERR_UNKNOWN));
}

void apps_inspect(settings_model_t * m)
{
    settings_apps_t * s = &m->apps;
    /* The list may have changed since it was painted. Never reinterpret a row
     * number as another package, even before the user reaches confirmation. */
    if(s->catalog.root && (!apps_reload(m) || !apps_matches(s, s->selected))) {
        apps_open_list(s, s->browsing_new);
        s->source_notice = apps_error(PKG_ERR_CHANGED);
        return;
    }
    const app_record_t * app = apps_selected(s);
    if(!app) return;
    if(app->available) {
        s->version_index = 0;
        s->screen        = APPS_VERSIONS;
        return;
    }
    if(m->backend->apps->measure) m->backend->apps->measure(&s->catalog.items[s->selected]);
    s->installing  = false;
    s->action      = APP_UPDATE;
    s->target      = (app_target_t){0};
    s->write_error = PKG_ERR_NONE;
    apps_return(m);
    if(!s->catalog.root || !strcmp(app->id, "menu")) return;
    snprintf(s->target.id, sizeof(s->target.id), "%s", app->id);
    inventory(m, CHECK_DETAIL);
}

void apps_execute(settings_model_t * m)
{
    settings_apps_t * s      = &m->apps;
    const package_plan_t * p = &s->catalog.plan;
    const app_record_t * a   = apps_selected(s);
    if(!a || !*p->token || s->action != p->action || strcmp(p->id, a->id) || strcmp(p->current, a->version)) {
        list_notice(s, apps_error(PKG_ERR_CHANGED));
        return;
    }
    s->target                = (app_target_t){0};
    s->target.previous_index = s->selected;
    strcpy(s->target.id, p->id);
    strcpy(s->target.version, p->version);
    strcpy(s->target.current, p->current);
    strcpy(s->target.source, p->source);
    strcpy(s->target.digest, p->digest);
    apps_start_job(m, PKG_APPLY, s->selected);
    if(s->job == PKG_IDLE) {
        s->screen = APPS_DETAIL;
        return;
    }
    s->stage = s->elapsed_ms = 0;
    s->screen                = APPS_RUNNING;
}

static bool same_offer(const settings_apps_t * s)
{
    const app_target_t * t = &s->target;
    if(t->local) {
        if(s->local_index < 0 || s->local_index >= s->catalog.local_count) return false;
        const local_app_t * f = &s->catalog.local[s->local_index];
        return !strcmp(f->id, t->id) && !strcmp(f->digest, t->digest) && !strcmp(f->version, t->version) &&
               !strcmp(f->source, t->source) && !strcmp(f->installed, t->current) && f->backup_only == t->backup_only &&
               !strcmp(f->backup_current, t->backup_current);
    }
    const app_record_t * a = apps_selected(s);
    return a && a->offer && !strcmp(a->id, t->id) && !strcmp(a->offer->digest, t->digest) &&
           !strcmp(a->offer->source, t->source) && !strcmp(a->offer->version, t->version) &&
           !strcmp(a->available ? "" : a->version, t->current) && a->offer->backup_only == t->backup_only &&
           !strcmp(a->offer->backup_current, t->backup_current);
}

void apps_install(settings_model_t * m, bool local)
{
    settings_apps_t * s         = &m->apps;
    const package_plan_t * plan = &s->catalog.plan;
    app_target_t * t            = &s->target;
    /* Carry the reviewed identity through download, not a new selection
     * reconstructed from an index in a mutable catalog. */
    *t = (app_target_t){.local = local, .backup_only = plan->backup_only};
    strcpy(t->id, plan->id);
    strcpy(t->current, plan->current);
    strcpy(t->source, plan->source);
    strcpy(t->version, plan->version);
    strcpy(t->digest, plan->digest);
    strcpy(t->backup_current, plan->backup_current);
    if(!*plan->token || plan->action != APP_UPDATE || !same_offer(s)) {
        s->catalog.plan  = (package_plan_t){0};
        s->download_only = false;
        list_notice(s, apps_error(PKG_ERR_CHANGED));
        return;
    }
    s->installing  = !*plan->current;
    s->write_error = PKG_ERR_NONE;
    s->action      = APP_UPDATE;
    s->stage = s->elapsed_ms = 0;
    s->backup_saved          = false;
    if(local) {
        inventory(m, CHECK_INSTALL);
    } else {
        apps_start_job(m, PKG_DOWNLOAD, s->selected);
        s->screen = s->job == PKG_IDLE ? APPS_VERSIONS : APPS_RUNNING;
        if(s->job == PKG_IDLE || s->download_only) s->catalog.plan = (package_plan_t){0};
        if(s->job == PKG_IDLE) s->download_only = false;
    }
}

static void begin_write(settings_model_t * m)
{
    settings_apps_t * s = &m->apps;
    bool local          = s->target.local;
    if(!same_offer(s)) {
        s->catalog.plan = (package_plan_t){0};
        list_notice(s, apps_error(PKG_ERR_CHANGED));
        return;
    }
    if(s->target.backup_only) {
        for(int i = 0; i < s->catalog.count; i++) {
            const app_record_t * a = &s->catalog.items[i];
            if(a->inventoried && !strcmp(a->id, s->target.id)) {
                strcpy(s->target.active_source, a->active_source);
                strcpy(s->target.active_digest, a->origin_digest);
                break;
            }
        }
    }
    apps_start_job(m, local ? PKG_LOCAL_INSTALL : PKG_INSTALL, local ? s->local_index : s->selected);
    if(s->job == PKG_IDLE) {
        s->catalog.plan = (package_plan_t){0};
        if(s->catalog.error == PKG_ERR_CHANGED) {
            apps_reload(m);
            list_notice(s, apps_error(PKG_ERR_CHANGED));
        } else
            s->screen = local ? APPS_LOCAL : APPS_VERSIONS;
    } else {
        s->stage = 2;
        if(!local) s->screen = APPS_RUNNING;
    }
}

/* A successful process exit isn't a receipt. Verify the live ID and origin
 * independently; a backup must NOT replace the active development version. */
static bool readback(settings_apps_t * s)
{
    const app_target_t * t = &s->target;
    const app_record_t * a = NULL;
    for(int i = 0; i < s->catalog.count; i++) {
        if(!s->catalog.items[i].available && !strcmp(s->catalog.items[i].id, t->id)) {
            s->selected = i;
            a           = &s->catalog.items[i];
            break;
        }
    }
    if(!s->catalog.inventory_ok || s->write_error != PKG_ERR_NONE) return false;
    if(s->action == APP_UNINSTALL) return !a && !s->catalog.probe_found && s->catalog.inventory_complete;
    if(!a || !a->inventoried || !s->catalog.probe_found) return false;
    if(t->backup_only)
        return !a->original_error && !strcmp(a->version, t->current) && !strcmp(a->active_source, t->active_source) &&
               !strcmp(a->origin_digest, t->active_digest) && !strcmp(a->original_version, t->version) &&
               !strcmp(a->original_source, t->source);
    return !strcmp(a->version, t->version) && !strcmp(a->active_source, t->source) &&
           (s->action != APP_UPDATE || !strcmp(a->origin_digest, t->digest));
}

static void completed(settings_model_t * m)
{
    settings_apps_t * s = &m->apps;
    if(!readback(s)) {
        list_notice(s, apps_error(s->write_error ? s->write_error : PKG_ERR_UNKNOWN));
        return;
    }
    if(s->action == APP_UNINSTALL) {
        /* Keep the next installed row focused, or the previous one at the end. */
        s->browsing_new = false;
        s->selected     = s->target.previous_index;
        while(s->selected >= 0 && !apps_matches(s, s->selected)) s->selected--;
        list_notice(s, "已卸载，保留个人数据和运行库");
        return;
    }
    if(m->backend->apps->measure) m->backend->apps->measure(&s->catalog.items[s->selected]);
    apps_open_list(s, false);
    s->backup_saved    = s->target.backup_only;
    s->local_installed = s->target.local && !s->backup_saved;
    s->stage           = app_operations[s->action].count;
    s->elapsed_ms      = 0;
    s->screen          = APPS_DONE;
}

static void inspected(settings_model_t * m, package_job_t job, int result)
{
    settings_apps_t * s = &m->apps;
    if(s->check == CHECK_INSTALL) {
        if(result > 0)
            begin_write(m);
        else {
            s->catalog.plan  = (package_plan_t){0};
            s->screen        = s->target.local ? APPS_LOCAL : APPS_VERSIONS;
            s->source_notice = apps_error(s->catalog.error);
        }
        return;
    }
    if(job == PKG_INVENTORY && result > 0 && (s->check == CHECK_DETAIL || s->action != APP_UNINSTALL) &&
       !s->write_error && s->catalog.probe_found) {
        apps_start_job(m, PKG_LIST, s->selected);
        if(s->job == PKG_LIST) return;
    }
    if(s->check == CHECK_RESULT) {
        completed(m);
        return;
    }
    const app_record_t * app = apps_selected(s);
    if(!app || strcmp(app->id, s->target.id) || (result > 0 && !app->inventoried)) {
        apps_reload(m);
        list_notice(s, apps_error(PKG_ERR_CHANGED));
        return;
    }
    if(result < 0) s->source_notice = apps_error(s->catalog.error);
    s->action = APP_UPDATE;
    apps_return(m);
}

void apps_package_result(settings_model_t * m, package_job_t job, int result, bool cancelled)
{
    settings_apps_t * s = &m->apps;
    if(job == PKG_INSTALL_PLAN || job == PKG_LOCAL_PLAN) {
        bool local = job == PKG_LOCAL_PLAN;
        if(cancelled || result < 0 || !*s->catalog.plan.token) {
            s->catalog.plan  = (package_plan_t){0};
            s->screen        = local ? APPS_LOCAL : APPS_VERSIONS;
            s->source_notice = cancelled ? "已取消" : apps_error(s->catalog.error);
        } else {
            s->screen  = local ? APPS_LOCAL_CONFIRM : APPS_CONFIRM;
            s->confirm = APP_CANCEL;
        }
    } else if(job == PKG_DOWNLOAD) {
        if(cancelled || result < 0) s->catalog.plan = (package_plan_t){0};
        s->screen = APPS_VERSIONS;
        if(!same_offer(s)) {
            s->catalog.plan = (package_plan_t){0};
            list_notice(s, apps_error(PKG_ERR_CHANGED));
        } else if(cancelled || result < 0)
            s->source_notice = cancelled ? "已取消" : apps_error(s->catalog.error);
        else if(s->download_only) {
            apps_selected(s)->offer->cached = true;
            s->source_notice = s->target.backup_only ? "已下载并校验，尚未备份" : "已下载并校验，尚未安装";
        } else
            inventory(m, CHECK_INSTALL);
        s->download_only = false;
    } else if(cancelled) {
        s->catalog.plan = (package_plan_t){0};
        if(job == PKG_PLAN)
            s->screen = APPS_DETAIL;
        else if(s->check == CHECK_DETAIL)
            apps_open_list(s, false);
        else
            s->screen = s->target.local ? APPS_LOCAL : APPS_VERSIONS;
        s->source_notice = "已取消";
    } else if(job == PKG_INVENTORY || job == PKG_LIST) {
        inspected(m, job, result);
    } else if(job == PKG_PLAN) {
        const app_record_t * a = apps_selected(s);
        if(result > 0 && a && !strcmp(a->id, s->catalog.plan.id) && s->action == s->catalog.plan.action) {
            s->screen  = APPS_CONFIRM;
            s->confirm = APP_CANCEL;
        } else {
            package_error_t error = result > 0 ? PKG_ERR_CHANGED : s->catalog.error;
            s->catalog.plan       = (package_plan_t){0};
            if(error == PKG_ERR_CHANGED || error == PKG_ERR_NO_CANDIDATE || error == PKG_ERR_BACKUP) {
                apps_reload(m);
                apps_open_list(s, false);
            }
            s->source_notice = apps_error(error);
        }
    } else {
        /* Never replay a failed or ambiguous mutation. The new catalog owns
         * no pointers into the old selection, even when the ID disappeared. */
        s->write_error = result > 0 ? PKG_ERR_NONE : s->catalog.error ? s->catalog.error : PKG_ERR_UNKNOWN;
        if(!apps_reload(m)) {
            list_notice(s, apps_error(PKG_ERR_UNKNOWN));
            return;
        }
        inventory(m, CHECK_RESULT);
    }
}
