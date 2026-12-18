#include "ui/radio.h"

/* The root keeps keyboard focus. R is text, not a scan shortcut.
 * Enter arrives separately on LV_EVENT_CLICKED. */
bool ui_radio_text_key(uint32_t key, bool ipv4)
{
    if(key == LV_KEY_ESC) return false;
    bool printable = ipv4 ? ((key >= '0' && key <= '9') || key == '.') : (key >= ' ' && key <= '~');
    if(setting_ui.text_input && (printable || key == LV_KEY_BACKSPACE || key == LV_KEY_DEL || key == LV_KEY_LEFT ||
                                 key == LV_KEY_RIGHT || key == LV_KEY_HOME || key == LV_KEY_END)) {
        if(printable && setting_ui.replace_text) lv_textarea_set_text(setting_ui.text_input, "");
        setting_ui.replace_text = false;
        lv_obj_send_event(setting_ui.text_input, LV_EVENT_KEY, &key);
    }
    return true;
}

static void position_cursor(lv_event_t * event)
{
    LV_UNUSED(event);
    setting_ui.replace_text = false;
}

void ui_ipv4_field(const ui_ipv4_grid_t * grid, int field, const char * label, const char * value)
{
    int id          = grid->first_id + field;
    lv_obj_t * cell = ui_box(setting_ui.body, 122 + (field % 2) * 204, 38 + (field / 2) * 48, 198, 43, 9, PANEL);
    if(grid->focus == id) ui_radio_focus(cell, 9);
    if(grid->manual && !grid->editing) ui_clickable(cell, ui_click_item, id);
    ui_text_at(cell, label, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 12, -10);
    if(!grid->editing || grid->focus != id) {
        ui_text_at(cell, value, base_font_16, grid->manual ? WHITE : 0xc4c6d0, LV_ALIGN_LEFT_MID, 12, 10);
        return;
    }
    setting_ui.text_input = ui_radio_single_line_input(cell, 178, 22, base_font_16);
    lv_obj_align(setting_ui.text_input, LV_ALIGN_LEFT_MID, 9, 10);
    /* Keep one extra character so an overlong entry is rejected,
     * not silently truncated into a different valid address. */
    lv_textarea_set_max_length(setting_ui.text_input, 16);
    lv_textarea_set_text(setting_ui.text_input, value);
    setting_ui.replace_text = true;
    lv_obj_add_event_cb(setting_ui.text_input, position_cursor, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(setting_ui.text_input, grid->changed, LV_EVENT_VALUE_CHANGED, NULL);
}

void ui_ip_confirm_discard(int selected)
{
    /* Swallow pointer clicks outside the dialog, including on the Back icon. */
    lv_obj_t * shade = ui_box(setting_ui.body, 0, 0, 536, BODY_H, 0, 0x000000);
    lv_obj_set_style_bg_opa(shade, LV_OPA_70, 0);
    lv_obj_add_flag(shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t * panel = ui_box(shade, 104, 19, 328, 132, 14, 0x202128);
    ui_center(panel, "放弃未保存的更改？", base_font_18, WHITE, 0, -36);
    ui_center(panel, "返回后将保留原来的网络配置。", base_font_14, MUTED, 0, -7);
    for(int i = 0; i < 2; i++) {
        int id            = i ? IP_DISCARD : IP_KEEP_EDITING;
        lv_obj_t * button = ui_box(panel, 14 + i * 153, 85, 147, 33, 9, PANEL);
        if(id == selected) ui_radio_focus(button, 9);
        ui_center(button, i ? "放弃更改" : "继续编辑", base_font_14, i ? 0xff928f : WHITE, 0, 0);
        ui_clickable(button, ui_click_item, id);
    }
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, "取消");
}
