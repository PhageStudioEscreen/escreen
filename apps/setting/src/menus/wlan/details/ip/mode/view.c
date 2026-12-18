#include "menus/wlan/view.h"

void wifi_ip_mode_show(const wifi_ip_editor_t * e)
{
    lv_obj_t * mode = ui_box(setting_ui.body, 122, 0, 402, 33, 9, PANEL);
    if(e->focus == IP_MODE) ui_radio_focus(mode, 9);
    if(!e->editing) ui_clickable(mode, ui_click_item, IP_MODE);
    ui_text_at(mode, "IP 分配", base_font_14, MUTED, LV_ALIGN_LEFT_MID, 12, 0);
    ui_center(mode, e->draft.manual ? "静态 IP" : "自动获取 (DHCP)", base_font_16, WHITE, 0, 0);
    ui_center(mode, LV_SYMBOL_LEFT, &lv_font_montserrat_12, MUTED, -91, 0);
    ui_center(mode, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, 91, 0);
}
