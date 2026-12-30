#include "menus/bluetooth/view.h"

#include <stdio.h>
#include <string.h>

enum { ROW_H = 32, LIST_X = 204, LIST_W = 320 };

void bt_device_row(lv_obj_t * group, int row, int id)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    bool selected           = b->focus == id;
    bool subpage            = b->page == BT_UNCOMMON_LIST;
    int row_height          = subpage ? BODY_H / BT_VISIBLE_ROWS : ROW_H;
    int row_width           = subpage ? 402 : LIST_W;
    lv_obj_t * line         = ui_box(group, 0, row * row_height, row_width, row_height, 0, PANEL);
    if(selected)
        ui_radio_focus(line, 10);
    else if(row)
        ui_box(line, 10, 0, row_width - 20, 1, 0, 0x303136);
    ui_clickable(line, ui_click_item, id);
    if(id == BT_MORE) {
        char count[16];
        snprintf(count, sizeof(count), "%d 台", b->uncommon);
        ui_text_at(line, "不常见设备", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 11, 0);
        ui_text_at(line, count, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -34, 0);
        ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, selected ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -11, 0);
        return;
    }
    const bt_device_t * d = &b->state.devices[id];
    bool battery          = d->connected && d->battery >= 0;
    bool offline          = !d->connected && !d->visible;
    const char * name     = bt_device_name(d);
    int width             = lv_text_get_width(name, strlen(name), base_font_16, 0);
    int indent            = 11;
    int type_width        = lv_text_get_width(bt_type_name(d->type), strlen(bt_type_name(d->type)), base_font_14, 0);
    int detail_right      = LV_MAX(85, 33 + type_width + 12);
    int reserved          = subpage ? detail_right + 82 : battery || offline ? detail_right + 49 : 45 + type_width;
    int limit             = row_width - indent - (d->connected ? 20 : 0) - reserved;
    lv_obj_t * label      = ui_text_at(line, name, base_font_16, offline ? MUTED : WHITE, LV_ALIGN_LEFT_MID, indent, 0);
    if(width > limit) {
        lv_obj_set_size(label, limit, lv_font_get_line_height(base_font_16));
        lv_obj_update_layout(label);
        lv_label_set_long_mode(label, selected ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
    if(d->connected) {
        const char * mark = b->state.audio_output == id && bt_is_audio(d) ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_OK;
        ui_text_at(line, mark, &lv_font_montserrat_12, CONNECTED, LV_ALIGN_LEFT_MID, 19 + LV_MIN(width, limit), 0);
    }
    if(subpage || battery || offline) {
        char detail[16];
        if(subpage && !d->rssi)
            snprintf(detail, sizeof(detail), "--");
        else if(subpage)
            snprintf(detail, sizeof(detail), "%d dBm", d->rssi);
        else if(battery)
            snprintf(detail, sizeof(detail), "%d%%", d->battery);
        else
            snprintf(detail, sizeof(detail), "离线");
        ui_text_at(line, detail, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -detail_right, 0);
    }
    ui_text_at(line, bt_type_name(d->type), base_font_14, d->connected ? CONNECTED : MUTED, LV_ALIGN_RIGHT_MID, -33, 0);
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, selected ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -12, 0);
}

void bt_list_scrollbar(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    if(b->count > BT_VISIBLE_ROWS) {
        int height      = BODY_H * BT_VISIBLE_ROWS / b->count;
        int y           = (BODY_H - height) * b->top / (b->count - BT_VISIBLE_ROWS);
        lv_obj_t * rail = ui_box(setting_ui.body, 529, 0, 3, BODY_H, 2, PANEL);
        ui_accent_gradient(ui_box(rail, 0, y, 3, height, 2, AZURE), LV_GRAD_DIR_VER);
    }
}

void bt_list_show(void)
{
    static const char * const titles[] = {"已连接", "已保存", "附近设备"};
    static const char * const empty[]  = {"暂无连接", "暂无已保存设备", "未发现附近设备"};
    const settings_bt_t * b            = &setting_ui.model.bt;
    int focus                          = b->focus;
    const char * hint                  = focus == BT_MORE       ? "进入"
                                         : focus == BT_REFRESH  ? "刷新"
                                         : focus == BT_SETTINGS ? "设置"
                                         : focus == BT_POWER    ? "切换"
                                                                : "详情";
    lv_label_set_text(setting_ui.hint_enter, hint);
    bt_power_show();
    if(!b->state.enabled) {
        lv_label_set_text(setting_ui.status, b->state.name);
        lv_obj_t * off = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        ui_center(off, "蓝牙已关闭", base_font_18, WHITE, 0, -13);
        ui_center(off, b->state.status == BT_READY ? "开启后可查看附近的设备" : "开启后可连接附近的设备", base_font_14,
                  MUTED, 0, 14);
        return;
    }
    bt_scan_show();
    bt_list_scrollbar();
    int end = LV_MIN(b->count, b->top + BT_VISIBLE_ROWS);
    for(int first = b->top, y = 0; first < end;) {
        int group_id = b->rows[first].group;
        int next     = first + 1;
        while(next < end && b->rows[next].group == group_id) next++;
        bool placeholder   = b->rows[first].id == BT_EMPTY;
        lv_obj_t * caption = ui_box(setting_ui.body, 122, y, 80, ROW_H, 0, NO_FILL);
        ui_text_at(caption, titles[group_id], base_font_14, group_id == BT_ACTIVE && !placeholder ? CONNECTED : MUTED,
                   LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t * group = ui_box(setting_ui.body, LIST_X, y, LIST_W, (next - first) * ROW_H, 10, PANEL);
        lv_obj_set_style_clip_corner(group, true, 0);
        if(placeholder)
            ui_text_at(group, empty[group_id], base_font_14, MUTED, LV_ALIGN_LEFT_MID, 11, 0);
        else
            for(int i = first; i < next; i++) bt_device_row(group, i - first, b->rows[i].id);
        y += (next - first) * ROW_H + 5;
        first = next;
    }
}
