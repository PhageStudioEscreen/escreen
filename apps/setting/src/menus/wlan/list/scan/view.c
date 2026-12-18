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
    snprintf(summary, sizeof(summary), "%d 个网络", w->count);
    bool scanning = w->state.flow.op == WIFI_SCANNING;
    ui_scan_show(&scan, scanning, focused, summary);
    if(!scanning && w->state.connected >= 0) ui_network_result(w->state.ping.state);
}
