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

static const char * protection(const settings_apps_t * s, const app_record_t * app)
{
    if(!s->catalog.root) return "源码预览，不会卸载应用";
    if(!strcmp(app->id, "menu")) return "系统桌面不能卸载";
    if(app->original_error) return "正式版备份异常，已停用卸载与恢复";
    if(!s->catalog.inventory_ok)
        return s->catalog.error == PKG_ERR_UNSUPPORTED ? "请升级包管理器后再管理应用" : "未能读取设备清单，暂不可操作";
    if(!app->inventoried) return "设备清单中没有匹配此版本的应用";
    if(*app->original_version) return "正式版受保护，不能直接卸载";
    if(!strcmp(app->id, "setting")) return "不能卸载正在使用的设置";
    if(!*app->uninstall_pick) return "设备未提供卸载选项";
    return NULL;
}

static void storage(const settings_apps_t * s, const app_record_t * app)
{
    const char * hint = protection(s, app);
    int offset        = hint ? -16 : 0;
    uint64_t total    = (uint64_t)app->size_kib + app->data_kib;
    lv_obj_t * panel  = ui_box(setting_ui.body, 122, 0, 402, 124, 11, PANEL);
    char text[24];
    bool unknown = app->size_unknown || app->data_unknown;
    if(unknown)
        snprintf(text, sizeof(text), "无法统计");
    else
        apps_size_text(text, total);
    ui_text_at(panel, app->source ? "存储占用（预览）" : "存储占用", base_font_16, WHITE, LV_ALIGN_TOP_LEFT, 17, 13);
    ui_text_at(panel, text, base_font_20, WHITE, LV_ALIGN_TOP_RIGHT, -17, 9);
    lv_obj_t * track = ui_box(panel, 17, hint ? 39 : 45, 368, 8, 4, 0x34343e);
    lv_obj_set_style_clip_corner(track, true, 0);
    if(total && !unknown) {
        int width = (int)((app->size_kib * 368ULL + total / 2) / total);
        if(app->size_kib && app->data_kib) width = LV_CLAMP(3, width, 365);
        if(width) ui_box(track, 0, 0, width, 8, 0, AZURE);
        if(width < 368) ui_box(track, width, 0, 368 - width, 8, 0, ROSE);
    }
    for(int i = 0; i < 2; i++) {
        int x = 17 + 193 * i;
        ui_box(panel, x, 74 + offset, 8, 8, 4, i ? ROSE : AZURE);
        ui_text_at(panel, i ? "用户数据" : "应用大小", base_font_14, MUTED, LV_ALIGN_TOP_LEFT, x + 15, 68 + offset);
        if(i ? app->data_unknown : app->size_unknown)
            snprintf(text, sizeof(text), "--");
        else
            apps_size_text(text, i ? app->data_kib : app->size_kib);
        ui_text_at(panel, text, base_font_16, WHITE, LV_ALIGN_TOP_LEFT, x + 15, 90 + offset);
    }
    if(hint) {
        lv_obj_t * note = ui_text_at(panel, hint, base_font_14, MUTED, LV_ALIGN_BOTTOM_LEFT, 17, -5);
        if(*app->original_version && !app->original_error)
            lv_label_set_text_fmt(note, "正式版 v%s 已受保护，不能直接卸载", app->original_version);
        lv_obj_set_style_max_width(note, 368, 0);
        lv_label_set_long_mode(note, LV_LABEL_LONG_SCROLL_CIRCULAR);
    }
}

static void confirm_dialog(const settings_apps_t * s, const app_record_t * app)
{
    lv_obj_t * shade = ui_box(setting_ui.body, 0, 0, 536, BODY_H, 0, 0x000000);
    lv_obj_set_style_bg_opa(shade, LV_OPA_70, 0);
    lv_obj_add_flag(shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * panel    = ui_box(shade, 69, 13, 398, 145, 14, 0x202128);
    const char * action = s->action == APP_CLEAR_DATA ? "清除配置" : app_operations[s->action].name;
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
        lv_label_set_text_fmt(note, "模拟更新至 v%s，不修改应用文件。", app->update_version);
    else if(s->action == APP_ROLLBACK)
        lv_label_set_text_fmt(note, "模拟回滚当前 v%s，不修改应用文件。", app->version);
    else if(s->action == APP_CLEAR_DATA)
        lv_label_set_text(note, setting_ui.model.backend->stage && !strcmp(app->id, "setting")
                                    ? "只清除应用配置，不重置系统偏好或删除存档。"
                                    : "下次启动时恢复出厂配置，保留存档和其他文件。");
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
    if(s->source_notice) {
        lv_label_set_text(setting_ui.status, s->source_notice);
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
    } else if(s->local_installed && !s->backup_saved) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(CONNECTED), 0);
        lv_label_set_text(setting_ui.status, "安装完成");
    } else if(m->write_failed) {
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
        lv_label_set_text_fmt(setting_ui.status, "%s失败，请重试", app_operations[s->failed_action].name);
    } else {
        const char * origin = apps_record_source(&s->catalog, app);
        if(*app->origin && !app->source) {
            const developer_t * developer = developer_lookup(app->signer);
            const char * badge = *app->signer ? developer_badge(developer) : "旧记录 · 无法核对签名";
            lv_label_set_text_fmt(setting_ui.status, "%s · %s%s", badge, origin, app->offline ? " · 本地安装" : "");
            lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(developer ? CONNECTED : 0xff928f), 0);
        } else
            lv_label_set_text_fmt(setting_ui.status, "来源：%s%s", origin, app->offline ? " · 本地安装" : "");
    }
    storage(s, app);
    bool restore     = apps_action_enabled(m, APP_RESTORE);
    bool uninstall   = s->catalog.root && !restore;
    bool rollback    = apps_action_enabled(m, APP_ROLLBACK);
    int count        = 2 + rollback + (restore || uninstall);
    int width        = (408 / count) - 6;
    bool interactive = false;
    int x            = 122;
    for(int i = 0; i < APP_ACTION_COUNT; i++) {
        if((i == APP_ROLLBACK && !rollback) || (i == APP_RESTORE && !restore) || (i == APP_UNINSTALL && !uninstall))
            continue;
        bool enabled      = apps_action_enabled(m, i);
        lv_obj_t * button = ui_box(setting_ui.body, x, 132, width, 39, 10, PANEL);
        x += width + 6;
        interactive |= enabled;
        if(enabled && s->action == (app_action_t)i) ui_radio_focus(button, 10);
        if(enabled)
            ui_clickable(button, ui_click_item, i);
        else
            lv_obj_set_style_opa(button, LV_OPA_40, 0);
        const char * label = app_operations[i].name;
        if(i == APP_UPDATE) {
            label = !s->catalog.root && app->update_version ? "模拟更新"
                    : app->update_version                   ? "更新 / 版本"
                                                            : "选择版本";
            for(int j = 0; j < app->offer_count; j++)
                if(app->offers[j].backup_only) {
                    label = "版本 / 备份";
                    break;
                }
        } else if(i == APP_CLEAR_DATA)
            label = "清除配置";
        else if(i == APP_ROLLBACK && !s->catalog.root)
            label = "模拟回滚";
        ui_center(button, label, base_font_16, i == APP_UNINSTALL ? 0xff928f : WHITE, 0, 0);
    }
    if(!interactive) ui_footer(false, true);
    lv_label_set_text(setting_ui.hint_enter, "操作");
    if(s->screen == APPS_CONFIRM) confirm_dialog(s, app);
}
