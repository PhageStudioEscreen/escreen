#include "ui/view.h"

static void focus_ring(lv_obj_t * obj, int width, int height, int radius)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x70baff), 0);
    lv_obj_set_style_bg_grad_color(obj, lv_color_hex(0xad81fa), 0);
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    ui_box(obj, 2, 2, width - 4, height - 4, radius - 2, PANEL);
}

static void toggle(lv_obj_t * parent, bool enabled, int height, int x, int y)
{
    int width        = height * 17 / 10;
    lv_obj_t * track = ui_box(parent, 0, 0, width, height, LV_RADIUS_CIRCLE, enabled ? 0x28b966 : 0x555761);
    lv_obj_align(track, LV_ALIGN_CENTER, x, y);
    int d = height - 4;
    ui_box(track, enabled ? width - d - 2 : 2, 2, d, d, LV_RADIUS_CIRCLE, 0xffffff);
}

void ui_show_tiles(void)
{
    const settings_model_t * m = &setting_ui.model;
    char scratch[SETTINGS_SUMMARY_SIZE];
    lv_obj_t * aside = ui_box(setting_ui.body, 12, 0, 148, BODY_H, 0, NO_FILL);
    ui_clickable(aside, ui_click_key, NAV_BACK);
    ui_icon(aside, m->home, 74, 57, 55);
    ui_center(aside, settings_pages[settings_home[m->home]]->title, base_font_18, WHITE, 0, 19);
    ui_center(aside, settings_summary(m, scratch), base_font_14, MUTED, 0, 46);
    settings_item_t selected = settings_item(m, m->tile);
    if(m->write_failed)
        lv_label_set_text(setting_ui.status, "设置未保存");
    else if(m->editing)
        lv_label_set_text_fmt(setting_ui.status, "调整%s", selected.label);
    else if(settings_pages[m->page]->status)
        lv_label_set_text(setting_ui.status, settings_pages[m->page]->status(m, scratch));
    else
        lv_label_set_text(setting_ui.status, settings_text(m, KEY_DEVICE_LABEL));
    const char * action = m->editing                     ? "确定"
                          : selected.kind == ITEM_LINK   ? "进入"
                          : selected.kind == ITEM_INFO   ? "返回"
                          : selected.kind == ITEM_TOGGLE ? "切换"
                                                         : "调整";
    lv_label_set_text(setting_ui.hint_enter, action);

    for(int i = 0; i < TILE_COUNT; i++) {
        settings_item_t item = settings_item(m, i);
        bool focused         = i == m->tile;
        bool editing         = focused && m->editing;
        lv_obj_t * card      = ui_box(setting_ui.body, 168 + 182 * (i % 2), 89 * (i / 2), 174, 82, 14, PANEL);
        if(focused) focus_ring(card, 174, 82, 14);
        ui_clickable(card, ui_click_item, i);
        ui_center(card, item.label, base_font_14, focused ? WHITE : 0xc4c6d0, 0, -15);
        const char * value = settings_value(m, i, scratch);
        int x              = item.kind == ITEM_TOGGLE ? -22 : item.kind == ITEM_LINK ? -8 : 0;
        ui_center(card, value, base_font_20, editing ? 0x96bffb : WHITE, x, 13);
        if(item.kind == ITEM_TOGGLE) toggle(card, settings_number(m, item.key), 22, 27, 13);
        if(item.kind == ITEM_LINK || editing)
            ui_center(card, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, editing ? BLUE : MUTED, 68, 13);
        if(editing) ui_center(card, LV_SYMBOL_LEFT, &lv_font_montserrat_14, BLUE, -68, 13);
    }
}
