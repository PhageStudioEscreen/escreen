#include "menus/wlan/view.h"
#include <stdio.h>

bool wifi_progress_update(void)
{
    static const char * const messages[] = {"正在断开连接", "正在连接网络", "正在验证身份", "正在获取 IP 地址",
                                            "正在测试互联网连接"};
    const wifi_snapshot_t * net = &setting_ui.model.wifi.state;
    const wifi_flow_t * f       = &net->flow;
    if(!f->count || f->op == WIFI_SET_PARAM) return false;
    char text[128];
    const char * message;
    const char * note = NULL;
    bool checking     = f->step < f->count && f->steps[f->step] == STEP_CHECK;
    if(f->step == f->count) {
        if(f->op == WIFI_JOINING) {
            snprintf(text, sizeof(text), "已加入  ·  %s", net->networks[f->id].ssid);
            message = text;
            note    = settings_wifi_ip(&net->networks[f->id], &net->ip[f->id], IP_ADDRESS);
            if(net->ping.state == NET_PING_IDLE)
                ui_network_status("尚未测试", MUTED);
            else
                ui_network_result(net->ping.state);
        } else
            message = f->op == WIFI_DISABLING ? "WLAN 已关闭" : f->op == WIFI_FORGETTING ? "已忽略网络" : "已断开连接";
    } else if(f->op == WIFI_JOINING && f->steps[f->step] == STEP_DISCONNECT && net->connected >= 0) {
        snprintf(text, sizeof(text), "正在断开 %s", net->networks[net->connected].ssid);
        message = text;
    } else if(f->steps[f->step] == STEP_IP && net->ip[f->id].manual)
        message = "正在配置静态 IP";
    else
        message = messages[f->steps[f->step]];
    if(checking) {
        ui_network_result(NET_PING_RUNNING);
        note = ui_network_check_note;
    }
    bool updated = ui_steps_update(f->step, f->elapsed_ms, f->duration_ms, message, note);
    if(checking) lv_label_set_text(setting_ui.hint_back, "跳过");
    return updated;
}

void wifi_progress_show(void)
{
    static const char * const steps[] = {"断开", "连接", "验证", "获取 IP", "测试网络"};
    const wifi_snapshot_t * net       = &setting_ui.model.wifi.state;
    const wifi_flow_t * f             = &net->flow;
    const settings_network_t * n      = &net->networks[f->id];
    bool joining                      = f->op == WIFI_JOINING;
    const char * heading              = joining                    ? "WLAN  /  连接网络"
                                        : f->op == WIFI_DISABLING  ? "WLAN  /  关闭 WLAN"
                                        : f->op == WIFI_FORGETTING ? "WLAN  /  忽略网络"
                                                                   : "WLAN  /  断开连接";
    ui_radio_heading(heading, n->ssid, n->security, MUTED);
    const char * labels[WIFI_STEP_COUNT];
    for(unsigned i = 0; i < f->count; i++)
        labels[i] = f->steps[i] == STEP_IP && net->ip[f->id].manual ? "配置 IP" : steps[f->steps[i]];
    ui_steps_create(labels, f->count);
    wifi_progress_update();
}
