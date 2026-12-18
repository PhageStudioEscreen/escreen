#include "menus/bluetooth/view.h"

#include <stdio.h>

void bt_uncommon_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    const char * icon       = NULL;
    char position[24]       = "";
    if(bt_valid_id(&b->state, b->focus)) {
        icon = bt_device_icon(b->state.devices[b->focus].type);
        for(int i = 0; i < b->count; i++) {
            if(b->rows[i].id == b->focus) {
                snprintf(position, sizeof(position), "%d / %d", i + 1, b->count);
                break;
            }
        }
    }
    ui_radio_heading_icon("蓝牙  /  不常见设备", "", position, MUTED, icon);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(MUTED), 0);
    lv_label_set_text(setting_ui.hint_enter, b->focus == BT_REFRESH ? "刷新" : "详情");
    bt_scan_show();
    if(!b->count) {
        lv_obj_t * empty = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        ui_center(empty, "暂未发现不常见设备", base_font_16, MUTED, 0, 0);
        return;
    }
    int visible     = LV_MIN(BT_VISIBLE_ROWS, b->count - b->top);
    lv_obj_t * list = ui_box(setting_ui.body, 122, 0, 402, visible * (BODY_H / BT_VISIBLE_ROWS), 10, PANEL);
    lv_obj_set_style_clip_corner(list, true, 0);
    for(int i = 0; i < visible; i++) bt_device_row(list, i, b->rows[b->top + i].id);
    bt_list_scrollbar();
}
