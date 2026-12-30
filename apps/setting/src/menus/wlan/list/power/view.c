#include "menus/wlan/view.h"

void wifi_power_show(void)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    ui_radio_power(w->state.enabled, w->cursor, 0, WIFI_SETTINGS);
    if(!w->state.enabled) {
        bool readonly = wifi_read_only(&w->state);
        lv_label_set_text(setting_ui.status, readonly ? wifi_status_text(&w->state) : "");
        lv_obj_t * off = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 14, PANEL);
        ui_center(off, readonly ? "WLAN 暂不可用" : "WLAN 已关闭", base_font_18, WHITE, 0, -12);
        ui_center(off, readonly ? "按 R 重新检测" : "开启后可查看附近的网络", base_font_14, MUTED, 0, 14);
    }
}
