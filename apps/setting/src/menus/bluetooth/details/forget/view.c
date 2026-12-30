#include "menus/bluetooth/view.h"

void bt_forget_button(lv_obj_t * btn, bool selected, bool confirm)
{
    if(selected) ui_radio_focus(btn, 9);
    ui_clickable(btn, ui_click_item, BT_UNPAIR);
    ui_center(btn, confirm ? "确认忽略" : "忽略设备", base_font_16, 0xff928f, 0, 0);
}

void bt_forget_confirm(const bt_device_t * d)
{
    bool accept = setting_ui.model.bt.accept;
    lv_label_set_text(setting_ui.title, "蓝牙  /  忽略设备");
    lv_label_set_text(setting_ui.hint_enter, accept ? "确认" : "取消");
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 11, PANEL);
    ui_center(panel, d->connected ? "断开连接并忽略此设备？" : "忽略此设备？", base_font_18, WHITE, 0, -60);
    ui_center(panel, d->address && *d->address ? d->address : "--", base_font_14, MUTED, 0, -33);
    /* Keep the destructive target clear of the original bottom-row button:
     * a second tap at the same position must not confirm the removal. */
    for(int i = 0; i < 2; i++) {
        lv_obj_t * button = ui_box(panel, 14 + 191 * i, 80, 183, 41, 9, 0x303136);
        if(i == (int)accept) ui_radio_focus(button, 9);
        ui_clickable(button, i ? ui_click_item : ui_click_key, i ? BT_CONFIRM_FORGET : NAV_BACK);
        ui_center(button, i ? "确认忽略" : "取消", base_font_16, i ? 0xff928f : WHITE, 0, 0);
    }
    ui_center(panel, d->retry == BT_RETRY_OFF ? "再次使用时需要重新配对" : "将关闭自动重连，再次使用时需要重新配对",
              base_font_14, MUTED, 0, 60);
}
