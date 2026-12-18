#include "menus/bluetooth/view.h"

#include <stdio.h>

static ui_scan_t scan;

void bt_scan_create(lv_obj_t * root)
{
    ui_scan_create(&scan, root);
}

void bt_scan_reset(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    ui_scan_reset(&scan, bt_is_list(b) && b->state.flow.op == BT_SCANNING);
}

void bt_scan_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    char summary[64];
    if(b->page == BT_UNCOMMON_LIST)
        snprintf(summary, sizeof(summary), "%d 台设备", b->count);
    else
        snprintf(summary, sizeof(summary), "%s  ·  %d 台设备", b->state.name, b->device_count);
    ui_scan_show(&scan, b->state.flow.op == BT_SCANNING, b->focus == BT_REFRESH, summary);
}
