#include "menus/bluetooth/view.h"

static bool input(settings_key_t key)
{
    settings_bt_t * b = &setting_ui.model.bt;
    if(key == NAV_BACK) return false;
    const bt_flow_t * f = &b->state.flow;
    if(f->count && !f->failed) {
        /* Confirm the passkey without rebuilding the animated panel. */
        if(f->waiting && key == NAV_ENTER) settings_input(&setting_ui.model, key);
        return true;
    }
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
    if(setting_ui.model.bt.page != BT_EDIT_NAME || key == LV_KEY_ESC) return false;
    bool printable = key >= ' ' && key <= '~';
    if(setting_ui.text_input && (printable || key == LV_KEY_BACKSPACE || key == LV_KEY_DEL || key == LV_KEY_LEFT ||
                                 key == LV_KEY_RIGHT || key == LV_KEY_HOME || key == LV_KEY_END)) {
        if(printable && setting_ui.replace_text) lv_textarea_set_text(setting_ui.text_input, "");
        setting_ui.replace_text = false;
        lv_obj_send_event(setting_ui.text_input, LV_EVENT_KEY, &key);
    }
    return true;
}

static void show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    if(!b->backend) {
        ui_footer(false, true);
        lv_label_set_text(setting_ui.status, "");
        ui_center(setting_ui.body, "蓝牙不可用", base_font_18, MUTED, 0, 0);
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
}

const settings_view_t bluetooth_view = {.create   = bt_scan_create,
                                        .reset    = bt_scan_reset,
                                        .input    = input,
                                        .text_key = text_key,
                                        .refresh  = bt_progress_update,
                                        .show     = show};
