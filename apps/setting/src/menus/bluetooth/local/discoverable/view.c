#include "menus/bluetooth/view.h"

void bt_discovery_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    lv_obj_t * btn          = ui_box(setting_ui.body, 122, 89, 402, 82, 12, PANEL);
    if(b->action == BT_DISCOVERABLE) ui_radio_focus(btn, 12);
    if(b->state.enabled)
        ui_clickable(btn, ui_click_item, BT_DISCOVERABLE);
    else
        lv_obj_set_style_opa(btn, LV_OPA_60, 0);
    const char * hint = !b->state.enabled       ? "开启蓝牙后可设置"
                        : b->state.discoverable ? "附近设备可以发现本机"
                                                : "附近设备无法发现本机";
    ui_text_at(btn, "可被发现", base_font_18, WHITE, LV_ALIGN_LEFT_MID, 18, -13);
    ui_text_at(btn, hint, base_font_14, MUTED, LV_ALIGN_LEFT_MID, 18, 14);
    ui_radio_switch(btn, b->state.discoverable, 26, 155, 0);
}
