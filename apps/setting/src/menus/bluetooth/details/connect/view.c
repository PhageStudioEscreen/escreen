#include "menus/bluetooth/view.h"

void bt_connect_button(lv_obj_t * btn, const bt_device_t * d, bool selected)
{
    bool offline        = !d->visible && !d->connected;
    const char * action = d->pairing == BT_BROADCAST_ONLY ? "仅广播，不支持配对"
                          : d->connected                  ? "断开连接"
                          : offline                       ? "不在附近"
                          : d->paired                     ? "连接"
                                                          : "配对并连接";
    if(selected) ui_radio_focus(btn, 9);
    if(!offline) ui_clickable(btn, ui_click_item, BT_PRIMARY);
    ui_center(btn, action, base_font_16, offline ? MUTED : WHITE, 0, 0);
}
