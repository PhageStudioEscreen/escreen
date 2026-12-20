#include "menus/apps/view.h"
#include <string.h>

static void confirm(const settings_apps_t * s, const char * action)
{
    for(int i = 0; i < 2; i++) {
        int id         = i ? APP_PROCEED : APP_CANCEL;
        lv_obj_t * btn = ui_box(setting_ui.body, 12 + i * 259, 134, 253, 37, 10, PANEL);
        if(s->confirm == id) ui_radio_focus(btn, 10);
        ui_center(btn, i ? action : "取消", base_font_16, i ? CONNECTED : WHITE, 0, 0);
        ui_clickable(btn, ui_click_item, id);
    }
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}

static lv_obj_t * line(lv_obj_t * panel, const char * text, const lv_font_t * font, uint32_t color, int y)
{
    lv_obj_t * label = ui_center(panel, text, font, color, 0, y);
    lv_obj_set_style_max_width(label, 474, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    return label;
}

void apps_import_show(const settings_apps_t * s)
{
    const app_catalog_t * catalog = &s->catalog;
    lv_obj_t * panel              = ui_box(setting_ui.body, 12, 0, 512, 126, 12, PANEL);
    lv_label_set_text(setting_ui.status, "");
    if(s->screen == APPS_LOCAL_CONFIRM) {
        const local_app_t * app = &catalog->local[s->local_index];
        lv_label_set_text(setting_ui.title, "应用  /  本地安装");
        bool other = strcmp(app->source, "official") != 0;
        lv_label_set_text(setting_ui.status, other ? "非官方源 · 签名已验证" : "官方签名已验证");
        if(other) lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(0xff928f), 0);
        lv_obj_t * title = line(panel, "", base_font_18, WHITE, -32);
        lv_label_set_text_fmt(title, "%s   v%s", app->name, app->version);
        line(panel, app->file, base_font_14, MUTED, -5);
        const char * display = apps_source_name(catalog, app->source);
        bool show_id         = other && strcmp(display, app->source);
        lv_label_set_text_fmt(line(panel, "", base_font_14, CONNECTED, 19), "来源：%s%s%s", display,
                              show_id ? " · " : "", show_id ? app->source : "");
        if(other || app->older)
            line(panel, app->older ? "降级可能导致数据不兼容，请确认已备份" : "非官方源，请确认信任此发布者后再安装",
                 base_font_14, 0xff928f, 44);
        confirm(s, app->older ? "确认降级" : app->upgrade ? "确认更换" : "确认安装");
        return;
    }
    bool rename = s->screen == APPS_RENAME;
    lv_label_set_text(setting_ui.title, rename              ? "软件源  /  重命名"
                                        : *catalog->replace ? "软件源  /  修改仓库地址"
                                                            : "添加自定义软件源");
    if(s->screen == APPS_TRUST) {
        lv_label_set_text(setting_ui.status, "请独立核对公钥指纹");
        lv_label_set_text_fmt(line(panel, "", base_font_16, WHITE, -43), "%s  ·  %s", catalog->publisher,
                              catalog->project);
        line(panel, "仅在 SHA-256 指纹与发布者提供的一致时信任", base_font_14, MUTED, -15);
        char first[33];
        lv_memcpy(first, catalog->fingerprint, 32);
        first[32] = 0;
        line(panel, first, base_font_16, WHITE, 13);
        line(panel, catalog->fingerprint + 32, base_font_16, WHITE, 39);
        confirm(s, *catalog->replace ? "信任并修改" : "信任并添加");
        return;
    }
    ui_footer(true, false);
    lv_label_set_text(setting_ui.hint_enter, rename ? "保存" : "检查");
    lv_label_set_text(setting_ui.hint_back, "取消");
    ui_text_at(panel, rename ? "软件源显示名称" : "GitHub 仓库地址", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 16, -40);
    lv_obj_t * field = ui_box(panel, 14, 41, 484, 43, 9, NO_FILL);
    ui_radio_focus(field, 9);
    lv_obj_t * input      = ui_radio_single_line_input(field, 460, 39, base_font_16);
    setting_ui.text_input = input;
    lv_obj_center(input);
    lv_obj_set_style_pad_top(input, 9, 0);
    lv_textarea_set_max_length(input, rename ? sizeof(catalog->alias) - 1 : sizeof(catalog->project) - 1);
    lv_textarea_set_placeholder_text(input, rename ? "名称" : "https://github.com/owner/repo");
    lv_textarea_set_text(input, rename ? catalog->alias : catalog->project);
    setting_ui.replace_text = true;
    ui_text_at(panel,
               s->source_notice ? s->source_notice
               : rename         ? "只改变显示名称，不改变签名身份"
                                : "可直接输入 owner/repo 或完整 GitHub 地址",
               base_font_14, s->source_notice ? 0xff928f : MUTED, LV_ALIGN_LEFT_MID, 16, 41);
    lv_obj_t * button = ui_box(setting_ui.body, 12, 134, 512, 37, 10, PANEL);
    ui_center(button, rename ? "保存名称" : "检查软件源", base_font_16, WHITE, 0, 0);
    ui_clickable(button, ui_click_key, NAV_ENTER);
}
