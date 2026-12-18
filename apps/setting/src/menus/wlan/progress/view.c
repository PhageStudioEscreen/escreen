#include "menus/wlan/view.h"
#include <stdio.h>

bool wifi_progress_update(void)
{
    static const char * const messages[] = {"正在断开连接", "正在连接网络", "正在验证身份", "正在获取 IP 地址",
                                            "正在检查网络"};
    const wifi_snapshot_t * net = &setting_ui.model.wifi.state;
    const wifi_flow_t * f       = &net->flow;
    if(!f->count) return false;
    char text[128];
    const char * message;
    if(f->step == f->count) {
        if(f->op == WIFI_JOINING) {
            snprintf(text, sizeof(text), "已连接  ·  %s",
                     settings_wifi_ip(&net->networks[f->id], &net->ip[f->id], IP_ADDRESS));
            message = text;
        } else
            message = f->op == WIFI_DISABLING ? "WLAN 已关闭" : f->op == WIFI_FORGETTING ? "已忽略网络" : "已断开连接";
    } else if(f->op == WIFI_JOINING && f->steps[f->step] == STEP_DISCONNECT && net->connected >= 0) {
        snprintf(text, sizeof(text), "正在断开 %s", net->networks[net->connected].ssid);
        message = text;
    } else if(f->steps[f->step] == STEP_IP && net->ip[f->id].manual)
        message = "正在配置静态 IP";
    else
        message = messages[f->steps[f->step]];
    return ui_steps_update(f->step, f->elapsed_ms, f->duration_ms, message, NULL);
}

void wifi_progress_show(void)
{
    static const char * const steps[] = {"断开", "连接", "验证", "获取 IP", "检查网络"};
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
