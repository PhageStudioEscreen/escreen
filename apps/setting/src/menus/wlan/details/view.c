#include "action.h"
#include "menus/wlan/view.h"

#include <stdio.h>
#include <string.h>

static void connected_facts(lv_obj_t * facts, const settings_network_t * n, const char * signal, const char * channel)
{
    const settings_wifi_t * w   = &setting_ui.model.wifi;
    const wifi_ip_config_t * ip = &w->state.ip[w->state.connected];
    char speed[24];
    if(n->mbps)
        snprintf(speed, sizeof(speed), "%u Mbps", n->mbps);
    else
        strcpy(speed, "未知");
    const char * labels[] = {"IP 地址",     "路由器",   "连接速度", "Wi-Fi 标准",
                             "频段 / 信道", "信号强度", "安全性",   "IP 设置"};
    const char * values[] = {settings_wifi_ip(n, ip, IP_ADDRESS),
                             settings_wifi_ip(n, ip, IP_ROUTER),
                             speed,
                             n->standard ? n->standard : "未知",
                             channel,
                             signal,
                             n->security,
                             ip->manual ? "静态 IP" : "DHCP"};
    ui_box(facts, 200, 10, 1, 106, 0, 0x303136);
    for(int i = 0; i < 8; i++) {
        bool entry      = i == 7;
        lv_obj_t * cell = ui_box(facts, 5 + 201 * (i % 2), 4 + 30 * (i / 2), 191, 28, 7, entry ? 0x272733 : NO_FILL);
        if(entry) {
            if(w->action == WIFI_IP) ui_radio_focus(cell, 7);
            ui_clickable(cell, ui_click_item, WIFI_IP);
            ui_text_at(cell, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, MUTED, LV_ALIGN_RIGHT_MID, -9, 0);
        }
        ui_text_at(cell, labels[i], base_font_14, entry ? WHITE : MUTED, LV_ALIGN_LEFT_MID, 8, 0);
        ui_text_at(cell, values[i], base_font_14, entry ? CONNECTED : WHITE, LV_ALIGN_RIGHT_MID, entry ? -25 : -8, 0);
    }
}

void wifi_show_network_details(void)
{
    const settings_wifi_t * w    = &setting_ui.model.wifi;
    int id                       = w->ids[w->cursor - 1];
    const settings_network_t * n = &w->state.networks[id];
    bool active                  = id == w->state.connected;
    const char * caption         = w->state.saved[id] ? "已保存" : "附近网络";
    uint32_t caption_color       = MUTED;
    if(active) {
        /* Joining a LAN alone does not establish internet access. */
        network_ping_state_t state = w->state.ping.state;
        bool offline               = state == NET_PING_NO_REPLY || state == NET_PING_UNAVAILABLE;
        caption = offline ? ui_network_offline : state == NET_PING_ONLINE ? "已连接" : "已加入 WLAN";
        if(w->state.observation.managed && offline) caption = "检测未通过";
        if(w->state.observation.managed && (!n->ip || !*n->ip)) caption = "暂无 IPv4";
        caption_color = offline ? 0xff928f : CONNECTED;
    }
    ui_radio_heading("WLAN  /  网络详情", n->ssid, caption, caption_color);
    lv_label_set_text(setting_ui.hint_enter, w->action == WIFI_IP ? "进入" : "确认");
    if(w->confirm) lv_label_set_text(setting_ui.hint_back, "取消");

    lv_obj_t * facts = ui_box(setting_ui.body, 122, 0, 402, 126, 11, PANEL);
    char signal[24], channel[24];
    snprintf(signal, sizeof(signal), "%d dBm", n->dbm);
    snprintf(channel, sizeof(channel), "%s · %u", n->band, n->channel);
    if(!n->dbm) strcpy(signal, "未知");
    if(!n->channel) strcpy(channel, "未知");
    if(active)
        connected_facts(facts, n, signal, channel);
    else {
        const char * labels[] = {"信号强度", "安全性", "频段 / 信道", "IP 地址"};
        const char * values[] = {signal, n->security, channel, "未分配"};
        for(int i = 0; i < 4; i++) {
            int x = 13 + 192 * (i % 2), y = -39 + 51 * (i / 2);
            ui_text_at(facts, labels[i], base_font_14, MUTED, LV_ALIGN_LEFT_MID, x, y);
            ui_text_at(facts, values[i], base_font_16, WHITE, LV_ALIGN_LEFT_MID, x, y + 23);
        }
    }

    int count = w->state.saved[id] ? 3 : 1;
    for(int i = 0; i < count; i++) {
        int x          = 122 + i * 136;
        lv_obj_t * btn = ui_box(setting_ui.body, x, 134, count == 1 ? 402 : 130, 37, 9, PANEL);
        if(i == w->action) ui_radio_focus(btn, 9);
        ui_clickable(btn, ui_click_item, i);
        uint32_t color = i == WIFI_FORGET ? 0xff928f : WHITE;
        ui_center(btn, wifi_actions[i]->label(w, id), base_font_14, color, i == WIFI_AUTO ? -20 : 0, 0);
        if(i == WIFI_AUTO) ui_radio_switch(btn, w->state.auto_join[id], 16, 33, 0);
    }
}
