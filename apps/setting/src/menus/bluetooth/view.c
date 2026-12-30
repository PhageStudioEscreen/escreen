#include "menus/bluetooth/view.h"

static bool input(settings_key_t key)
{
    settings_bt_t * b = &setting_ui.model.bt;
    if(b->state.pending || b->state.flow.committed) return true;
    if(key == NAV_BACK) return false;
    if(bt_progress_key(key)) return true;
    if(b->page != BT_EDIT_NAME) return false;
    if(key == NAV_ENTER && setting_ui.text_input) {
        if(bt_save_name(b, lv_textarea_get_text(setting_ui.text_input)))
            setting_ui.dirty = true;
        else
            bt_name_error();
    }
    return true;
}

static bool text_key(uint32_t key)
{
    if(setting_ui.model.bt.state.pending) return true;
    return setting_ui.model.bt.page == BT_EDIT_NAME && ui_radio_text_key(key, false);
}

static void show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    if(!b->backend) {
        ui_footer(false, true);
        ui_radio_heading("设置  /  蓝牙", "", "蓝牙", MUTED);
        lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        ui_center(panel, "蓝牙功能开发中", base_font_20, WHITE, 0, -15);
        ui_center(panel, "暂不支持搜索、配对和连接设备", base_font_14, MUTED, 0, 16);
        return;
    } else if(bt_status_text(b->state.status)) {
        ui_footer(false, true);
        lv_label_set_text(setting_ui.status, "");
        ui_center(setting_ui.body, bt_status_text(b->state.status), base_font_18, WHITE, 0, -13);
        ui_center(setting_ui.body, "状态恢复后将自动刷新", base_font_14, MUTED, 0, 15);
    } else if(b->state.flow.count)
        bt_progress_show();
    else if(b->page == BT_LOCAL)
        bt_local_show();
    else if(b->page == BT_EDIT_NAME)
        bt_name_show();
    else if(b->page == BT_UNCOMMON_LIST)
        bt_uncommon_show();
    else if(b->page == BT_DETAIL)
        bt_detail_show();
    else
        bt_list_show();
    if(b->state.pending)
        ui_network_status("正在应用…", MUTED);
    else if(b->state.failure && !bt_status_text(b->state.status))
        ui_network_status(b->state.failure, 0xff928f);
    else if(b->forgotten_ms && bt_is_list(b) && b->state.status == BT_READY)
        ui_network_status("已忽略设备", CONNECTED);
}

const settings_view_t bluetooth_view = {.create   = bt_scan_create,
                                        .reset    = bt_scan_reset,
                                        .input    = input,
                                        .text_key = text_key,
                                        .refresh  = bt_progress_update,
                                        .show     = show};
