#include "menus/wlan/view.h"

#include <string.h>

static lv_obj_t *password_count, *password_hint, *join_label;

void wifi_password_feedback(bool invalid)
{
    unsigned length = strlen(lv_textarea_get_text(setting_ui.text_input));
    bool too_long   = length > WIFI_PASSWORD_MAX;
    const char * prompt =
        setting_ui.model.wifi.state.simulated ? "模拟连接，请使用 8 至 63 位测试密码" : "请输入 8 至 63 位密码";
    const char * hint = too_long ? "密码最多 63 个字符" : invalid ? "密码至少需要 8 个字符" : prompt;
    lv_label_set_text_fmt(password_count, "%u / %u", length, (unsigned)WIFI_PASSWORD_MAX);
    lv_label_set_text(password_hint, hint);
    lv_obj_set_style_text_color(password_hint, lv_color_hex(invalid || too_long ? 0xff928f : MUTED), 0);
    lv_obj_set_style_text_color(join_label, lv_color_hex(!too_long && length >= WIFI_PASSWORD_MIN ? WHITE : MUTED), 0);
}

static void password_changed(lv_event_t * event)
{
    LV_UNUSED(event);
    wifi_password_feedback(false);
}

void wifi_show_password(void)
{
    const settings_wifi_t * w    = &setting_ui.model.wifi;
    const settings_network_t * n = &w->state.networks[w->ids[w->cursor - 1]];
    ui_radio_heading("WLAN  /  加入网络", n->ssid, n->security, MUTED);
    lv_label_set_text(setting_ui.hint_enter, "连接");
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    ui_text_at(panel, "网络密码", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 15, -40);
    password_count   = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -15, -40);
    password_hint    = ui_text_at(panel, "", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 15, 41);
    lv_obj_t * field = ui_box(panel, 14, 41, 374, 43, 9, NO_FILL);
    ui_radio_focus(field, 9);
    setting_ui.text_input = ui_radio_single_line_input(field, 352, 39, &lv_font_montserrat_18);
    lv_textarea_set_password_mode(setting_ui.text_input, true);
    lv_textarea_set_password_show_time(setting_ui.text_input, 0);
    lv_textarea_set_max_length(setting_ui.text_input, WIFI_PASSWORD_MAX + 1);
    lv_textarea_set_placeholder_text(setting_ui.text_input, "使用键盘输入密码");
    lv_obj_center(setting_ui.text_input);
    lv_obj_set_style_pad_top(setting_ui.text_input, 9, 0);
    lv_obj_set_style_text_font(setting_ui.text_input, base_font_16, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_text_color(setting_ui.text_input, lv_color_hex(MUTED), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_t * btn = ui_box(setting_ui.body, 122, 134, 402, 37, 9, 0x202128);
    join_label     = ui_center(btn, "连接", base_font_16, WHITE, 0, 0);
    ui_clickable(btn, ui_click_key, NAV_ENTER);
    lv_obj_add_event_cb(setting_ui.text_input, password_changed, LV_EVENT_VALUE_CHANGED, NULL);
    wifi_password_feedback(false);
}
