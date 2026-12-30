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
    lv_obj_remove_flag(lv_obj_get_parent(setting_ui.hint_back), LV_OBJ_FLAG_HIDDEN);
    ui_scan_reset(&scan, bt_is_list(b) && b->state.flow.op == BT_SCANNING);
}

void bt_scan_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    if(b->state.status == BT_READY && b->state.flow.op == BT_SCANNING && b->focus == BT_REFRESH)
        lv_label_set_text(setting_ui.hint_enter, "取消");
    char summary[192];
    if(b->state.truncated)
        snprintf(summary, sizeof(summary), "仅显示前 %d 台设备", BT_CAPACITY);
    else if(b->page == BT_UNCOMMON_LIST)
        snprintf(summary, sizeof(summary), "%d 台设备", b->count);
    else
        snprintf(summary, sizeof(summary), "%s  ·  %d 台设备", b->state.name, b->device_count);
    bool scanning = b->state.flow.op == BT_SCANNING;
    ui_scan_show(&scan, scanning, b->focus == BT_REFRESH, summary);
    if(scanning && b->state.status == BT_READY) {
        lv_label_set_text_fmt(setting_ui.status, "扫描中 · %d%s 台", b->device_count, b->state.truncated ? "+" : "");
        lv_obj_align(scan.spinner, LV_ALIGN_RIGHT_MID, -110, 0);
    }
}
