#include "menus/bluetooth/view.h"

void bt_connect_button(lv_obj_t * btn, const bt_device_t * d, bool selected)
{
    bool live           = setting_ui.model.bt.state.status == BT_READY;
    bool offline        = !d->visible && !d->connected && !(live && d->paired);
    bool busy           = d->retry == BT_RETRY_BUSY;
    const char * action = busy ? "重连中…"
                          : d->pairing == BT_BROADCAST_ONLY && !d->connected
                              ? (live ? (d->paired ? "已阻止，返回" : "此设备不可配对，返回") : "仅广播，不支持配对")
                          : d->connected ? "断开连接"
                          : offline      ? "不在附近"
                          : d->paired    ? "连接"
                                         : "配对并连接";
    if(selected) ui_radio_focus(btn, 9);
    if(!offline && !busy) ui_clickable(btn, ui_click_item, BT_PRIMARY);
    ui_center(btn, action, base_font_16, offline || busy ? MUTED : WHITE, 0, 0);
}
