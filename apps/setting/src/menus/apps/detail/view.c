#include "menus/apps/view.h"

#include <stdio.h>
#include <string.h>

void apps_size_text(char text[24], uint64_t kib)
{
    if(kib < 1024) {
        snprintf(text, 24, "%u KB", (unsigned)kib);
        return;
    }
    unsigned unit       = kib < 1024 * 1024 ? 1024 : 1024 * 1024;
    unsigned scaled     = (unsigned)((100 * kib + unit / 2) / unit);
    const char * suffix = unit == 1024 ? "MB" : "GB";
    if(scaled % 10)
        snprintf(text, 24, "%u.%02u %s", scaled / 100, scaled % 100, suffix);
    else
        snprintf(text, 24, "%u.%u %s", scaled / 100, scaled / 10 % 10, suffix);
}

static void storage(const app_record_t * app)
{
    uint64_t total   = (uint64_t)app->size_kib + app->data_kib;
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 124, 11, PANEL);
    char text[24];
    bool unknown = app->size_unknown || app->data_unknown;
    if(unknown)
        snprintf(text, sizeof(text), "无法统计");
    else
        apps_size_text(text, total);
    ui_text_at(panel, app->source ? "存储占用（预览）" : "存储占用", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 17, 13);
    ui_text_at(panel, text, base_font_20, WHITE, LV_ALIGN_TOP_RIGHT, -17, 9);
    lv_obj_t * track = ui_box(panel, 17, 45, 368, 8, 4, 0x34343e);
    lv_obj_set_style_clip_corner(track, true, 0);
    if(total && !unknown) {
        int width = (int)((app->size_kib * 368ULL + total / 2) / total);
        if(app->size_kib && app->data_kib) width = LV_CLAMP(3, width, 365);
        if(width) ui_box(track, 0, 0, width, 8, 0, AZURE);
        if(width < 368) ui_box(track, width, 0, 368 - width, 8, 0, ROSE);
    }
    for(int i = 0; i < 2; i++) {
        int x = 17 + 193 * i;
        ui_box(panel, x, 74, 8, 8, 4, i ? ROSE : AZURE);
        ui_text_at(panel, i ? "用户数据" : "应用大小", base_font_14, MUTED, LV_ALIGN_TOP_LEFT, x + 15, 68);
        if(i ? app->data_unknown : app->size_unknown)
            snprintf(text, sizeof(text), "--");
        else
            apps_size_text(text, i ? app->data_kib : app->size_kib);
        ui_text_at(panel, text, base_font_16, WHITE, LV_ALIGN_TOP_LEFT, x + 15, 90);
    }
}

static void confirm_dialog(const settings_apps_t * s, const app_record_t * app)
{
    lv_obj_t * shade = ui_box(setting_ui.body, 0, 0, 536, BODY_H, 0, 0x000000);
    lv_obj_set_style_bg_opa(shade, LV_OPA_70, 0);
    lv_obj_add_flag(shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * panel    = ui_box(shade, 69, 13, 398, 145, 14, 0x202128);
    const char * action = app->available ? "安装" : app_operations[s->action].name;
    lv_obj_t * title    = ui_center(panel, "", base_font_18, WHITE, 0, -43);
    lv_obj_set_style_max_width(title, 366, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_SCROLL_CIRCULAR);
    if(s->action == APP_ROLLBACK)
        lv_label_set_text_fmt(title, "回滚「%s」至 v%s？", app->name, app->rollback_version);
    else if(s->action == APP_CLEAR_DATA)
        lv_label_set_text_fmt(title, "清除「%s」的用户配置？", app->name);
    else
        lv_label_set_text_fmt(title, "%s「%s」？", action, app->name);
    lv_obj_t * note = ui_center(panel, "", base_font_14, MUTED, 0, -11);
    lv_obj_set_style_max_width(note, 366, 0);
    lv_label_set_long_mode(note, LV_LABEL_LONG_SCROLL_CIRCULAR);
    if(s->action == APP_UPDATE)
        lv_label_set_text_fmt(note, "将更新至 v%s，保留用户数据。", app->update_version);
    else if(s->action == APP_ROLLBACK)
        lv_label_set_text_fmt(note, "当前 v%s，保留用户数据，旧版可能不兼容。", app->version);
    else if(s->action == APP_CLEAR_DATA)
        lv_label_set_text(note, setting_ui.model.backend->stage && !strcmp(app->id, "setting")
                                    ? "只清除应用配置，不重置系统偏好或删除存档。"
                                    : "下次启动时恢复出厂配置，保留存档和其他文件。");
    else if(s->catalog.root)
        lv_label_set_text(note, "仅预览卸载流程，不会删除应用和用户数据。");
    else if(app->size_unknown || app->data_unknown)
        lv_label_set_text(note, "应用和用户数据将被删除。");
    else {
        char size[24];
        apps_size_text(size, s->released_kib);
        lv_label_set_text_fmt(note, "应用和用户数据将被删除，释放 %s。", size);
    }
    for(int i = 0; i < 2; i++) {
        int id            = i ? APP_PROCEED : APP_CANCEL;
        lv_obj_t * button = ui_box(panel, 15 + i * 188, 91, 180, 39, 10, PANEL);
        if(s->confirm == id) ui_radio_focus(button, 10);
        uint32_t color   = !i ? WHITE : (s->action == APP_UPDATE || s->action == APP_ROLLBACK) ? CONNECTED : 0xff928f;
        lv_obj_t * label = ui_center(button, "取消", base_font_16, color, 0, 0);
        if(i) lv_label_set_text_fmt(label, "确认%s", action);
        ui_clickable(button, ui_click_item, id);
    }
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}

void apps_detail_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_apps_t * s  = &m->apps;
    const app_record_t * app   = apps_selected(s);
    lv_label_set_text(setting_ui.title, "应用  /  详情");
    if(s->local_installed) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(CONNECTED), 0);
        lv_label_set_text(setting_ui.status, "安装完成");
    } else if(m->write_failed) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
        lv_label_set_text_fmt(setting_ui.status, "%s失败，请重试", app_operations[s->failed_action].name);
    } else {
        const char * origin = apps_record_source(&s->catalog, app);
        lv_label_set_text_fmt(setting_ui.status, "来源：%s%s", origin, app->offline ? " · 本地安装" : "");
    }
    storage(app);
    bool rollback = apps_action_enabled(m, APP_ROLLBACK);
    int width     = rollback ? 96 : 130;
    int x         = 122;
    for(int i = 0; i < APP_ACTION_COUNT; i++) {
        if(i == APP_ROLLBACK && !rollback) continue;
        bool enabled      = apps_action_enabled(m, i);
        lv_obj_t * button = ui_box(setting_ui.body, x, 132, width, 39, 10, PANEL);
        x += width + 6;
        if(enabled && s->action == (app_action_t)i) ui_radio_focus(button, 10);
        if(enabled)
            ui_clickable(button, ui_click_item, i);
        else
            lv_obj_set_style_opa(button, LV_OPA_40, 0);
        ui_center(button, i == APP_UPDATE ? (app->update_version ? "更新 / 版本" : "选择版本") : app_operations[i].name,
                  base_font_16, i == APP_UNINSTALL ? 0xff928f : WHITE, 0, 0);
    }
    lv_label_set_text(setting_ui.hint_enter, "操作");
    if(s->screen == APPS_CONFIRM) confirm_dialog(s, app);
}
