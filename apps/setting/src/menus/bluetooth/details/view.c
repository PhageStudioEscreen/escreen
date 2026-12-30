#include "menus/bluetooth/view.h"

#include <stdio.h>
#include <string.h>

void bt_detail_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    const bt_device_t * d   = &b->state.devices[b->focus];
    bool retry              = bt_action_available(b, BT_RECONNECT);
    bool audio              = b->state.status == BT_INTERACTIVE && bt_is_audio(d);
    ui_radio_heading_icon("蓝牙  /  设备详情", bt_device_name(d),
                          d->connected ? "已连接"
                          : d->paired  ? "已保存"
                                       : "附近设备",
                          d->connected ? CONNECTED : MUTED, bt_device_icon(d->type));
    if(b->state.status == BT_READY && b->confirm) {
        bt_forget_confirm(d);
        return;
    }
    lv_label_set_text(setting_ui.hint_enter, b->action == BT_RECONNECT         ? "切换"
                                             : d->pairing == BT_BROADCAST_ONLY ? "返回"
                                             : b->action == BT_AUDIO           ? "切换"
                                             : b->action == BT_UNPAIR          ? "确认"
                                             : d->connected                    ? "断开"
                                             : d->paired                       ? "连接"
                                                                               : "配对");
    if(b->confirm) lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * facts = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    char signal[40];
    if(b->state.status == BT_READY && !d->rssi && d->connected && d->battery >= 0)
        snprintf(signal, sizeof(signal), "--  ·  %d%%", d->battery);
    else if(b->state.status == BT_READY && !d->rssi && (d->visible || d->connected))
        snprintf(signal, sizeof(signal), "--");
    else if(d->connected && d->battery >= 0)
        snprintf(signal, sizeof(signal), "%d dBm  ·  %d%%", d->rssi, d->battery);
    else if(d->visible || d->connected)
        snprintf(signal, sizeof(signal), "%d dBm", d->rssi);
    else
        snprintf(signal, sizeof(signal), "离线");
    const char * labels[] = {"设备类型", "连接协议", "蓝牙地址",
                             d->connected && d->battery >= 0 ? "信号 / 电量" : "信号强度"};
    const char * values[] = {bt_type_name(d->type), d->transport && *d->transport ? d->transport : "--",
                             d->address && *d->address ? d->address : "--", signal};
    for(int i = 0; i < 4; i++) {
        int x = 13 + 192 * (i % 2);
        int y = -39 + 51 * (i / 2);
        ui_text_at(facts, labels[i], base_font_14, MUTED, LV_ALIGN_LEFT_MID, x, y);
        lv_obj_t * value = ui_text_at(facts, values[i], base_font_16, WHITE, LV_ALIGN_LEFT_MID, x, y + 23);
        lv_obj_set_style_max_width(value, 182, 0);
        lv_label_set_long_mode(value, LV_LABEL_LONG_SCROLL_CIRCULAR);
    }

    int count = 1 + audio + retry + d->paired;
    int width = (402 - (count - 1) * 6) / count;
    bt_connect_button(ui_box(setting_ui.body, 122, 134, width, 37, 9, PANEL), d, b->action == BT_PRIMARY);
    if(audio) bt_audio_button(ui_box(setting_ui.body, 128 + width, 134, width, 37, 9, PANEL));
    if(retry) {
        lv_obj_t * button = ui_box(setting_ui.body, 128 + width, 134, width, 37, 9, PANEL);
        if(b->action == BT_RECONNECT) ui_radio_focus(button, 9);
        ui_clickable(button, ui_click_item, BT_RECONNECT);
        ui_center(button, "自动重连", base_font_16, WHITE, -20, 0);
        ui_radio_switch(button, d->retry != BT_RETRY_OFF, 16, 36, 0);
        const char * hint = d->retry == BT_RETRY_FAILED       ? "重连未完成"
                            : d->retry == BT_RETRY_BUSY       ? "正在重连"
                            : d->retry == BT_RETRY_PAUSED     ? "重连已暂停"
                            : b->state.background_unavailable ? "后台未就绪"
                            : b->action == BT_RECONNECT ? (b->state.background ? "后台重连" : "设置前台有效")
                            : d->retry == BT_RETRY_WAIT ? "等待重连"
                                                        : NULL;
        if(hint)
            ui_text_at(setting_ui.body, hint, base_font_14, d->retry == BT_RETRY_FAILED ? 0xff928f : MUTED,
                       LV_ALIGN_TOP_LEFT, 63 - lv_text_get_width(hint, strlen(hint), base_font_14, 0) / 2, 136);
    }
    if(d->paired)
        bt_forget_button(ui_box(setting_ui.body, 524 - width, 134, width, 37, 9, PANEL), b->action == BT_UNPAIR,
                         b->confirm);
}
