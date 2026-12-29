#include "menus/apps/view.h"

#include <string.h>

bool apps_progress_update(void)
{
    const settings_apps_t * s = &setting_ui.model.apps;
    if(s->screen != APPS_RUNNING && s->screen != APPS_DONE) return false;
    const app_record_t * app   = apps_selected(s);
    const app_operation_t * op = &app_operations[s->action];
    bool done                  = s->screen == APPS_DONE;
    const app_stage_t * stage  = done ? NULL : &op->stages[s->stage];
    const bool known           = !app->size_unknown && !app->data_unknown;
    char size[24];
    const char * note = NULL;
    if(done) {
        apps_version_show(app);
        if(s->action == APP_UPDATE) {
            lv_label_set_text_fmt(setting_ui.status, s->installing ? "已安装 v%s" : "已更新至 v%s", app->version);
            note = s->installing ? "可从桌面启动" : "已保留用户数据";
        } else if(s->action == APP_ROLLBACK) {
            lv_label_set_text_fmt(setting_ui.status, "已回滚至 v%s", app->version);
            note = !strcmp(app->id, "setting") ? "退出设置后重新打开生效" : "已保留用户数据";
        } else if(s->action == APP_CLEAR_DATA) {
            note = "下次启动时恢复出厂配置";
        } else if(known) {
            apps_size_text(size, s->released_kib);
            lv_label_set_text_fmt(setting_ui.status, "已释放 %s", size);
        }
    } else if(s->action == APP_UPDATE)
        lv_label_set_text_fmt(setting_ui.status, "目标版本 v%s",
                              app->offer ? app->offer->version : app->update_version);
    else if(s->action == APP_ROLLBACK) {
        lv_label_set_text_fmt(setting_ui.status, "目标版本 v%s", app->rollback_version);
        note = "保留用户数据";
    } else if(s->action == APP_CLEAR_DATA)
        note = "保留存档和其他文件";
    else if(known) {
        apps_size_text(size, s->released_kib);
        lv_label_set_text_fmt(setting_ui.status, "将释放 %s", size);
    }
    const char * message = done ? (s->installing ? "安装完成" : op->result) : stage->message;
    if(s->job == PKG_DOWNLOAD) message = "正在下载并校验";
    if(s->job == PKG_INSTALL) message = "正在安装应用";
    lv_obj_update_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN,
                       s->job == PKG_INSTALL || s->job == PKG_ROLLBACK);
    return ui_steps_update(s->stage, s->elapsed_ms, done || s->job != PKG_IDLE ? 0 : stage->ms, message, note);
}

void apps_progress_show(void)
{
    const settings_apps_t * s  = &setting_ui.model.apps;
    const app_operation_t * op = &app_operations[s->action];
    ui_footer(false, true);
    lv_label_set_text_fmt(setting_ui.title, "应用  /  %s",
                          s->download_only ? "下载"
                          : s->installing  ? "安装"
                                           : op->name);
    lv_label_set_text(setting_ui.status, "");
    const char * labels[RADIO_MAX_STEPS];
    for(unsigned i = 0; i < op->count; i++) labels[i] = op->stages[i].label;
    ui_steps_create(labels, s->download_only ? 2 : op->count);
    apps_progress_update();
}
