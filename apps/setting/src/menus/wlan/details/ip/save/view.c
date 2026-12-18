#include "menus/wlan/view.h"

static lv_obj_t * ip_hint;

void wifi_ip_feedback(bool invalid)
{
    lv_label_set_text(ip_hint, invalid ? setting_ui.model.wifi.editor.error : "输入数字和点，按 Enter 确认");
    lv_obj_set_style_text_color(ip_hint, lv_color_hex(invalid ? 0xff928f : MUTED), 0);
}

void wifi_ip_save_show(const wifi_ip_editor_t * e)
{
    lv_obj_t * save = ui_box(setting_ui.body, 122, 134, 402, 37, 9, 0x202128);
    if(e->focus == IP_SAVE) ui_radio_focus(save, 9);
    ip_hint = ui_center(save, "保存", base_font_14, WHITE, 0, 0);
    if(e->error)
        wifi_ip_feedback(true);
    else if(e->editing) {
        wifi_ip_feedback(false);
        ui_clickable(save, ui_click_key, NAV_ENTER);
    } else
        ui_clickable(save, ui_click_item, IP_SAVE);
}
