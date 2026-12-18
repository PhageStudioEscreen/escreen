#include "menus/bluetooth/view.h"

#include <stdio.h>

void bt_detail_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    const bt_device_t * d   = &b->state.devices[b->focus];
    bool audio              = bt_is_audio(d);
    ui_radio_heading_icon("蓝牙  /  设备详情", bt_device_name(d),
                          d->connected ? "已连接"
                          : d->paired  ? "已保存"
                                       : "附近设备",
                          d->connected ? CONNECTED : MUTED, bt_device_icon(d->type));
    lv_label_set_text(setting_ui.hint_enter, d->pairing == BT_BROADCAST_ONLY ? "返回"
                                             : b->action == BT_AUDIO         ? "切换"
                                             : b->action == BT_UNPAIR        ? "确认"
                                             : d->connected                  ? "断开"
                                             : d->paired                     ? "连接"
                                                                             : "配对");
    if(b->confirm) lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * facts = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    char signal[40];
    if(d->connected && d->battery >= 0)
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

    int count = 1 + audio + d->paired;
    int width = (402 - (count - 1) * 6) / count;
    bt_connect_button(ui_box(setting_ui.body, 122, 134, width, 37, 9, PANEL), d, b->action == BT_PRIMARY);
    if(audio) bt_audio_button(ui_box(setting_ui.body, 128 + width, 134, width, 37, 9, PANEL));
    if(d->paired)
        bt_forget_button(ui_box(setting_ui.body, 524 - width, 134, width, 37, 9, PANEL), b->action == BT_UNPAIR,
                         b->confirm);
}
