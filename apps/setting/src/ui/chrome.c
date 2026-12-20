#include "ui/view.h"

void ui_footer(bool typing, bool busy)
{
    lv_obj_add_flag(setting_ui.adjust_keys, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN, busy || typing);
    lv_obj_update_flag(setting_ui.enter_keys, LV_OBJ_FLAG_HIDDEN, busy);
    lv_obj_update_flag(setting_ui.erase_keys, LV_OBJ_FLAG_HIDDEN, !typing);
}

static void keycap(lv_obj_t * parent, settings_key_t key, const char * label, int x, int width)
{
    const lv_font_t * font = key <= NAV_DOWN ? &lv_font_montserrat_12 : base_font_14;
    lv_obj_t * cap         = ui_key_face(parent, label, font, x, 0, width);
    ui_clickable(cap, ui_click_key, key);
}

static lv_obj_t *row_keys, *value_keys;

/* Pages with direct adjustments have no Enter/edit mode. Keep Esc in its
 * usual spot and give the two arrow pairs distinct, clickable legends. */
static lv_obj_t * adjust_keys_create(lv_obj_t * root)
{
    lv_obj_t * keys = ui_box(root, 14, 212, 370, 22, 0, NO_FILL);
    row_keys        = ui_box(keys, 0, 0, 120, 22, 0, NO_FILL);
    value_keys      = ui_box(keys, 208, 0, 120, 22, 0, NO_FILL);
    keycap(row_keys, NAV_UP, LV_SYMBOL_UP, 0, 29);
    keycap(row_keys, NAV_DOWN, LV_SYMBOL_DOWN, 35, 29);
    ui_text_at(row_keys, "选择", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 70, 0);
    keycap(value_keys, NAV_LEFT, LV_SYMBOL_LEFT, 0, 29);
    keycap(value_keys, NAV_RIGHT, LV_SYMBOL_RIGHT, 35, 29);
    ui_text_at(value_keys, "调整", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 70, 0);
    lv_obj_add_flag(keys, LV_OBJ_FLAG_HIDDEN);
    return keys;
}

void ui_adjust_footer(bool multiple_rows)
{
    ui_footer(false, true);
    lv_obj_update_flag(row_keys, LV_OBJ_FLAG_HIDDEN, !multiple_rows);
    lv_obj_set_x(value_keys, multiple_rows ? 208 : 0);
    lv_obj_remove_flag(setting_ui.adjust_keys, LV_OBJ_FLAG_HIDDEN);
}

static void erase_char(lv_event_t * event)
{
    LV_UNUSED(event);
    setting_ui.replace_text = false;
    if(setting_ui.text_input) lv_textarea_delete_char(setting_ui.text_input);
}

void ui_chrome(lv_obj_t * root)
{
    lv_obj_t * accent = ui_box(root, 14, 9, 3, 17, 0, AZURE);
    ui_accent_gradient(accent, LV_GRAD_DIR_VER);
    lv_obj_t * header = ui_box(root, 25, 0, 497, BODY_Y, 0, NO_FILL);
    setting_ui.title  = ui_text_at(header, "设置", base_font_18, WHITE, LV_ALIGN_LEFT_MID, 0, 0);
    setting_ui.status = ui_text_at(header, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_max_width(setting_ui.status, 310, 0);
    lv_label_set_long_mode(setting_ui.status, LV_LABEL_LONG_SCROLL_CIRCULAR);
    setting_ui.adjust_keys = adjust_keys_create(root);
    setting_ui.nav_keys    = ui_box(root, 14, 212, 200, 22, 0, NO_FILL);
    keycap(setting_ui.nav_keys, NAV_LEFT, LV_SYMBOL_LEFT, 0, 29);
    keycap(setting_ui.nav_keys, NAV_RIGHT, LV_SYMBOL_RIGHT, 35, 29);
    keycap(setting_ui.nav_keys, NAV_UP, LV_SYMBOL_UP, 70, 29);
    keycap(setting_ui.nav_keys, NAV_DOWN, LV_SYMBOL_DOWN, 105, 29);
    setting_ui.hint_nav   = ui_text_at(setting_ui.nav_keys, "选择", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 140, 0);
    setting_ui.erase_keys = ui_box(root, 14, 212, 150, 22, 0, NO_FILL);
    ui_clickable(setting_ui.erase_keys, erase_char, 0);
    ui_key_face(setting_ui.erase_keys, "Backspace", base_font_14, 0, 0, 86);
    ui_text_at(setting_ui.erase_keys, "删除", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 92, 0);
    setting_ui.enter_keys = ui_box(root, 260, 212, 140, 22, 0, NO_FILL);
    keycap(setting_ui.enter_keys, NAV_ENTER, "Enter", 0, 49);
    setting_ui.hint_enter = ui_text_at(setting_ui.enter_keys, "进入", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 55, 0);
    lv_obj_t * back_keys  = ui_box(root, 451, 212, 80, 22, 0, NO_FILL);
    keycap(back_keys, NAV_BACK, "Esc", 0, 37);
    setting_ui.hint_back = ui_text_at(back_keys, "返回", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 43, 0);
}
