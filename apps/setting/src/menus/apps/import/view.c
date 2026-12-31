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
    bool rename = s->screen == APPS_RENAME;
    lv_label_set_text(setting_ui.title, rename              ? "软件源  /  重命名"
                                        : *catalog->replace ? "软件源  /  修改仓库地址"
                                                            : "添加自定义软件源");
    if(s->screen == APPS_TRUST) {
        const developer_t * developer = developer_lookup(catalog->fingerprint);
        lv_obj_set_style_max_width(setting_ui.status, 275, 0);
        lv_label_set_text(setting_ui.status, developer_badge(developer));
        lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(developer ? CONNECTED : 0xff928f), 0);
        lv_label_set_text_fmt(line(panel, "", base_font_16, WHITE, -43), "%s  ·  %s", catalog->publisher,
                              catalog->project);
        line(panel,
             developer ? "请独立核对以下完整 SHA-256 指纹，认证不代表软件安全"
                       : "第三方开发者未经认证，请先独立核对以下完整指纹",
             base_font_14, developer ? MUTED : 0xff928f, -15);
        char first[33];
        lv_memcpy(first, catalog->fingerprint, 32);
        first[32] = 0;
        line(panel, first, base_font_16, WHITE, 13);
        line(panel, catalog->fingerprint + 32, base_font_16, WHITE, 39);
        confirm(s, *catalog->replace ? "已核对，信任并修改" : "已核对，信任并添加");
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
