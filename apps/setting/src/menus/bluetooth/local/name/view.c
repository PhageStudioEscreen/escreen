#include "menus/bluetooth/view.h"

#include <string.h>

static lv_obj_t *hint, *counter;

void bt_name_button(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    lv_obj_t * btn          = ui_box(setting_ui.body, 122, 0, 402, 82, 12, PANEL);
    if(b->action == BT_NAME) ui_radio_focus(btn, 12);
    ui_clickable(btn, ui_click_item, BT_NAME);
    ui_text_at(btn, "本机名称", base_font_18, WHITE, LV_ALIGN_LEFT_MID, 18, -13);
    lv_obj_t * name = ui_text_at(btn, b->state.name, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 18, 14);
    lv_obj_set_style_max_width(name, 322, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    ui_text_at(btn, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, MUTED, LV_ALIGN_RIGHT_MID, -39, 0);
}

static void feedback(bool invalid)
{
    const char * name = lv_textarea_get_text(setting_ui.text_input);
    unsigned len      = strlen(name);
    lv_label_set_text_fmt(counter, "%u / %u", len, (unsigned)BT_NAME_MAX);
    bool too_long      = len > BT_NAME_MAX;
    const char * error = name[strspn(name, " ")] ? "保存失败，请重试" : "名称不能为空或只包含空格";
    lv_label_set_text(hint, too_long ? "名称最多 24 个字符" : invalid ? error : "附近设备将看到这个名称");
    lv_obj_set_style_text_color(hint, lv_color_hex(invalid || too_long ? 0xff928f : MUTED), 0);
}

static void field_event(lv_event_t * event)
{
    if(lv_event_get_code(event) == LV_EVENT_PRESSED)
        setting_ui.replace_text = false;
    else
        feedback(false);
}

void bt_name_error(void)
{
    feedback(true);
}

void bt_name_show(void)
{
    const bt_snapshot_t * s = &setting_ui.model.bt.state;
    ui_radio_heading("蓝牙  /  本机名称", "", "本机", MUTED);
    ui_footer(true, false);
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_label_set_text(setting_ui.hint_enter, "保存");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    ui_text_at(panel, "设备名称", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 15, -40);
    counter          = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -15, -40);
    hint             = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 15, 41);
    lv_obj_t * field = ui_box(panel, 14, 41, 374, 43, 9, NO_FILL);
    ui_radio_focus(field, 9);
    lv_obj_t * edit       = ui_radio_single_line_input(field, 352, 39, base_font_16);
    setting_ui.text_input = edit;
    lv_obj_center(edit);
    lv_obj_set_style_pad_top(edit, 9, 0);
    lv_textarea_set_max_length(edit, BT_NAME_MAX + 1);
    const char * draft = setting_ui.model.bt.name_draft;
    lv_textarea_set_text(edit, *draft ? draft : s->name);
    setting_ui.replace_text = true;
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_t * btn = ui_box(setting_ui.body, 122, 134, 402, 37, 9, 0x202128);
    ui_center(btn, "保存", base_font_16, WHITE, 0, 0);
    ui_clickable(btn, ui_click_key, NAV_ENTER);
    feedback(s->failure != NULL);
    if(s->pending) lv_obj_add_state(edit, LV_STATE_DISABLED);
}
