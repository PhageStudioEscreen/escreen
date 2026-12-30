#include "menus/wlan/view.h"

#include <string.h>

static int network_top;

/* The current network echoes the three warm bands of the WLAN icon. */
static void network_marks(lv_event_t * event)
{
    int id                         = (int)(intptr_t)lv_event_get_user_data(event);
    const settings_network_t * net = &setting_ui.model.wifi.state.networks[id];
    lv_layer_t * layer             = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_target(event), &area);
    int x = area.x2 - 41, y = area.y1 + 15;
    static const uint32_t bands[] = {0xffebe1, 0xffb9a2, 0xf47da3};
    lv_color_t ink                = lv_color_hex(0xbfc1cc);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center      = (lv_point_t){x, y + 7};
    arc.start_angle = 227;
    arc.end_angle   = 313;
    arc.width       = 3;
    int bars        = !net->dbm ? 0 : net->dbm >= -55 ? 3 : net->dbm >= -70 ? 2 : 1;
    for(int i = 0; i < 3; i++) {
        arc.radius = 5 + 4 * i;
        arc.color  = id == setting_ui.model.wifi.state.connected ? lv_color_hex(bands[i]) : ink;
        arc.opa    = i < bars ? LV_OPA_COVER : LV_OPA_30;
        lv_draw_arc(layer, &arc);
    }
    if(net->secure) {
        arc.color       = ink;
        arc.center      = (lv_point_t){x - 22, y - 1};
        arc.radius      = 4;
        arc.start_angle = 180;
        arc.end_angle   = 360;
        arc.width       = 2;
        arc.opa         = LV_OPA_COVER;
        lv_draw_arc(layer, &arc);
        lv_draw_rect_dsc_t lock;
        lv_draw_rect_dsc_init(&lock);
        lock.bg_color  = ink;
        lock.radius    = 2;
        lv_area_t rect = {x - 27, y - 1, x - 18, y + 6};
        lv_draw_rect(layer, &lock, &rect);
    }
}

static void network_row(lv_obj_t * parent, int row, int index)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    int id                    = w->ids[index - 1];
    bool active               = id == w->state.connected;
    bool focused              = index == w->cursor;
    lv_obj_t * line           = ui_box(parent, 0, row * 32, 320, 32, 0, PANEL);
    if(focused)
        ui_radio_focus(line, 10);
    else if(row && index - 1 != w->cursor)
        ui_box(line, 10, 0, 300, 1, 0, 0x303136);
    ui_clickable(line, ui_click_item, index);
    lv_obj_add_event_cb(line, network_marks, LV_EVENT_DRAW_POST, (void *)(intptr_t)id);
    const settings_network_t * net = &w->state.networks[id];
    ui_text_at(line, net->band, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -81, 0);
    const char * name = net->ssid;
    lv_obj_t * ssid   = ui_text_at(line, name, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 11, 0);
    int width         = lv_text_get_width(name, strlen(name), base_font_16, 0);
    int name_limit    = active ? 148 : 168;
    if(width > name_limit) {
        lv_obj_set_size(ssid, name_limit, lv_font_get_line_height(base_font_16));
        lv_obj_update_layout(ssid);
        lv_label_set_long_mode(ssid, focused ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_DOT);
    }
    if(active) {
        ui_text_at(line, LV_SYMBOL_OK, &lv_font_montserrat_12, CONNECTED, LV_ALIGN_LEFT_MID,
                   19 + LV_MIN(width, name_limit), 0);
    }
    ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, focused ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -12, 0);
}

void wifi_show_networks(void)
{
    const settings_wifi_t * w = &setting_ui.model.wifi;
    bool scan                 = w->state.enabled && w->cursor == w->count + 1;
    bool gear                 = w->cursor == WIFI_SETTINGS;
    lv_label_set_text(setting_ui.hint_enter, gear ? "设置" : !w->cursor ? "切换" : scan ? "刷新" : "详情");
    wifi_power_show();
    if(!w->state.enabled) {
        network_top = 0;
        return;
    }
    wifi_scan_show(scan);

    /* Empty groups have a visible placeholder but no selectable index.
     * Scroll by whole rows: a sliver of the previous group must not pin
     * its caption on top of the next one after disconnecting. */
    static const char * const groups[] = {"当前连接", "已保存", "附近网络"};
    static const char * const empty[]  = {"未连接", "附近暂无已保存的网络", "未发现其他网络"};
    const int capacity                 = BODY_H / 32;
    int selected_row = w->cursor, rows_total = 0;
    for(int g = 0; g < WIFI_GROUPS; g++) {
        if(!w->group_size[g] && selected_row > rows_total) selected_row++;
        rows_total += LV_MAX(1, w->group_size[g]);
    }
    if(scan || w->cursor == 1)
        network_top = 0;
    else if(w->cursor && !gear)
        network_top = LV_CLAMP(selected_row - capacity, network_top, selected_row - 1);
    network_top = LV_CLAMP(0, network_top, LV_MAX(0, rows_total - capacity));
    if(rows_total > capacity) {
        int height      = BODY_H * capacity / rows_total;
        int top         = (BODY_H - height) * network_top / (rows_total - capacity);
        lv_obj_t * rail = ui_box(setting_ui.body, 529, 0, 3, BODY_H, 2, PANEL);
        ui_accent_gradient(ui_box(rail, 0, top, 3, height, 2, AZURE), LV_GRAD_DIR_VER);
    }
    int skip = network_top;
    int y = 0, first = 1;
    for(int g = 0; g < WIFI_GROUPS; g++) {
        int count = w->group_size[g], rows = LV_MAX(1, count);
        if(skip >= rows) {
            skip -= rows;
            first += count;
            continue;
        }
        int visible = LV_MIN(rows - skip, (BODY_H - y) / 32);
        if(!visible) break;
        lv_obj_t * caption = ui_box(setting_ui.body, 122, y, 80, 32, 0, NO_FILL);
        ui_text_at(caption, groups[g], base_font_14, g == WIFI_CURRENT && count ? CONNECTED : MUTED, LV_ALIGN_LEFT_MID,
                   0, 0);
        lv_obj_t * group = ui_box(setting_ui.body, 204, y, 320, visible * 32, 10, PANEL);
        lv_obj_set_style_clip_corner(group, true, 0);
        if(!count) ui_text_at(group, empty[g], base_font_14, MUTED, LV_ALIGN_LEFT_MID, 11, 0);
        for(int row = 0; count && row < visible; row++) network_row(group, row, first + skip + row);
        first += count;
        skip = 0;
        y += visible * 32 + 5;
    }
}
