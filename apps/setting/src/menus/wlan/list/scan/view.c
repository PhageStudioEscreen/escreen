#include "menus/wlan/view.h"
#include <stdio.h>

static ui_scan_t scan;

void wifi_scan_create(lv_obj_t * root)
{
    ui_scan_create(&scan, root);
}

void wifi_scan_reset(void)
{
    ui_scan_reset(&scan, setting_ui.model.wifi.state.flow.op == WIFI_SCANNING);
}

void wifi_scan_show(bool focused)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    char summary[32];
    snprintf(summary, sizeof(summary), "%d%s 个网络", w->count, w->state.observation.truncated ? "+" : "");
    bool scanning = w->state.flow.op == WIFI_SCANNING;
    ui_scan_show(&scan, scanning, focused, summary);
    if(scanning) return;
    switch(w->state.observation.scan) {
        case SCAN_TIMEOUT: ui_network_status("扫描超时", MUTED); break;
        case SCAN_FAILED: ui_network_status("扫描失败", MUTED); break;
        case SCAN_REFUSED: ui_network_status("暂时无法扫描", MUTED); break;
        default:
            if(wifi_read_only(&w->state))
                ui_network_status("仅可查看", MUTED);
            else if(w->state.connected >= 0) {
                if(w->state.observation.managed &&
                   (w->state.ping.state == NET_PING_NO_REPLY || w->state.ping.state == NET_PING_UNAVAILABLE))
                    ui_network_status("检测未通过", 0xff928f);
                else
                    ui_network_result(w->state.ping.state);
            }
    }
}
