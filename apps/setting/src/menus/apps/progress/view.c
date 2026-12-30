#include "menus/apps/view.h"

#include <string.h>

/* The step widget belongs to the current identity panel. Inventory, plan and
 * post-write verification have their own spinner, not a timed install stage. */
bool apps_progress_update(void)
{
    const settings_apps_t * s = &setting_ui.model.apps;
    if(s->screen != APPS_RUNNING && s->screen != APPS_DONE) return false;
    if(s->job != PKG_IDLE && s->job != PKG_DOWNLOAD && s->job != PKG_INSTALL && s->job != PKG_APPLY) return false;
    const app_record_t * app = apps_selected(s);
    if(!app) return false;
    const app_operation_t * op = &app_operations[s->action];
    bool done                  = s->screen == APPS_DONE;
    bool preview               = !s->catalog.root && s->action != APP_CLEAR_DATA;
    const app_stage_t * stage  = done ? NULL : &op->stages[s->stage];
    const char * message       = done ? (s->installing ? "安装完成" : op->result) : stage->message;
    const char * note          = NULL;
    if(done) {
        apps_version_show(app);
        if(s->action == APP_UPDATE && s->backup_saved) {
            lv_label_set_text_fmt(setting_ui.status, "正式版备份 v%s", app->original_version);
            message = *s->target.backup_current ? "已更新正式版备份" : "已保存正式版备份";
            note    = "仍使用开发版";
        } else if(s->action == APP_UPDATE) {
            lv_label_set_text_fmt(setting_ui.status, s->installing ? "已安装 v%s" : "已更新至 v%s", app->version);
            note = s->installing ? "可从桌面启动" : "已保留用户数据";
        } else if(s->action == APP_ROLLBACK || s->action == APP_RESTORE) {
            lv_label_set_text_fmt(setting_ui.status, s->action == APP_RESTORE ? "已恢复至 v%s" : "已回滚至 v%s",
                                  app->version);
            note = !strcmp(app->id, "setting") ? "退出设置后重新打开生效" : "已保留用户数据";
        } else if(s->action == APP_CLEAR_DATA)
            note = "下次启动时恢复出厂配置";
    } else if(s->action == APP_UPDATE) {
        lv_label_set_text_fmt(setting_ui.status, "目标版本 v%s",
                              s->catalog.root ? s->target.version : app->update_version);
        if(s->job == PKG_DOWNLOAD) message = s->cancelling ? "正在取消" : "正在下载并校验";
        if(s->job == PKG_INSTALL) message = s->target.backup_only ? "正在保存正式版备份" : "正在安装应用";
        if(s->target.backup_only && !s->download_only) note = "继续使用开发版";
    } else if(s->action == APP_ROLLBACK || s->action == APP_RESTORE) {
        lv_label_set_text_fmt(setting_ui.status, "目标版本 v%s",
                              s->action == APP_RESTORE ? app->original_version : app->rollback_version);
        note = "保留用户数据";
    } else if(s->action == APP_CLEAR_DATA)
        note = "保留存档和其他文件";
    else if(s->action == APP_UNINSTALL)
        note = "保留个人数据和共享运行库";
    if(preview) {
        lv_label_set_text(setting_ui.status, "模拟演示，不修改应用文件");
        if(done) message = "演示完成";
    }
    lv_obj_update_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN,
                       s->job != PKG_IDLE && !apps_job_cancellable(s));
    unsigned step = done && s->action == APP_UPDATE && s->target.local ? 1 : s->stage;
    return ui_steps_update(step, s->elapsed_ms, done || s->job != PKG_IDLE ? 0 : stage->ms, message, note);
}

void apps_progress_show(void)
{
    const settings_apps_t * s  = &setting_ui.model.apps;
    const app_operation_t * op = &app_operations[s->action];
    bool backup = s->action == APP_UPDATE && (s->screen == APPS_DONE ? s->backup_saved : s->target.backup_only);
    ui_footer(false, true);
    lv_label_set_text_fmt(setting_ui.title, "应用  /  %s",
                          s->download_only ? "下载"
                          : backup         ? "正式版备份"
                          : s->installing  ? "安装"
                                           : op->name);
    lv_label_set_text(setting_ui.status, "");
    const char * labels[RADIO_MAX_STEPS];
    for(unsigned i = 0; i < op->count; i++) labels[i] = op->stages[i].label;
    if(backup && op->count) labels[op->count - 1] = "备份";
    unsigned count = s->download_only ? 2 : op->count;
    if(s->screen == APPS_DONE && s->action == APP_UPDATE && s->target.local) count = 1;
    ui_steps_create(labels, count);
    apps_progress_update();
}
