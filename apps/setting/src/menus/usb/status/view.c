#include "menus/usb/view.h"
#include "ui/controls.h"

#include <string.h>

static const char * fact(usb_fact_t state, const char * yes, const char * no)
{
    return state == USB_YES ? yes : state == USB_NO ? no : "未知";
}

static const char * speed_label(const usb_info_t * s)
{
    if(!strcmp(s->speed, "high-speed")) return "高速  ·  480 Mbps";
    if(!strcmp(s->speed, "full-speed")) return "全速  ·  12 Mbps";
    if(!strcmp(s->speed, "super-speed")) return "超高速  ·  5 Gbps";
    if(!strcmp(s->speed, "low-speed")) return "低速  ·  1.5 Mbps";
    return s->link == USB_DETACHED ? "未协商" : "未知";
}

static void field(lv_obj_t * panel, int row, const char * label, const char * value)
{
    lv_obj_t * line = ui_box(panel, 0, 41 * row, 402, 41, 0, NO_FILL);
    if(row) ui_box(line, 13, 0, 376, 1, 0, 0x303136);
    ui_text_at(line, label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t * text = ui_text_at(line, value, base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_obj_set_style_max_width(text, 235, 0);
    lv_label_set_long_mode(text, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

static void detail(const settings_model_t * m)
{
    const usb_info_t * s = &m->data.usb_info;
    lv_label_set_text_fmt(setting_ui.title, "USB  /  %s", settings_item(m, m->tile).label);
    lv_label_set_text(setting_ui.hint_enter, "刷新");
    lv_label_set_text(setting_ui.hint_nav, "切换");
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 123, 11, PANEL);
    const char * note;
    if(usb_managed(m) && !usb_enabled(m)) {
        ui_center(panel, "USB 已关闭", base_font_18, WHITE, 0, -14);
        ui_center(panel, m->tile == USB_POWER ? "重新开启将恢复上次的功能配置" : "请先在设备连接中开启 USB",
                  base_font_14, MUTED, 0, 15);
        note = "功能配置已保留";
    } else if(s->mode != USB_OBSERVED) {
        ui_center(panel, usb_link_label(s), base_font_18, WHITE, 0, 0);
        note = "状态恢复后自动更新";
    } else if(m->tile == USB_POWER) {
        field(panel, 0, "设备控制器", s->controller);
        field(panel, 1, "连接状态", usb_link_label(s));
        field(panel, 2, "协商速率", speed_label(s));
        note = "协商速率不是实际传输速度";
    } else if(m->tile == USB_DEBUG) {
        field(panel, 0, "ADB 功能", s->adb ? "已配置" : "未配置");
        field(panel, 1, "调试服务", fact(s->adb_service, "运行中", "未检测到"));
        field(panel, 2, "数据端点", fact(s->adb_endpoints, "已检测到", "未就绪"));
        note = "电脑授权状态请在电脑端确认";
    } else if(m->tile == USB_TRANSFER) {
        field(panel, 0, "MTP 功能", s->mtp ? "已配置" : "未配置");
        field(panel, 1, "传输服务", fact(s->mtp_service, "运行中", "未检测到"));
        field(panel, 2, "设备连接", usb_link_label(s));
        note = s->mtp ? "请在电脑端确认文件访问" : "当前 USB 组合未启用文件传输";
    } else {
        char link[64];
        if(*s->interface)
            lv_snprintf(link, sizeof(link), "%s  ·  %s", s->interface, fact(s->carrier, "链路已连接", "链路断开"));
        else
            lv_snprintf(link, sizeof(link), "%s", s->network == USB_NET_NONE ? "未配置" : "无法确定接口");
        field(panel, 0, s->network == USB_NET_NONE ? "共享网络" : usb_protocol_label(s), link);
        field(panel, 1, "本机 IPv4", fact(s->ipv4, s->address, "未分配"));
        field(panel, 2, "默认网关", fact(s->route, *s->gateway ? s->gateway : "直连", "未设置"));
        note = s->network == USB_NET_NONE ? "当前 USB 组合未启用网络"
               : s->link == USB_DETACHED  ? "请先用数据线连接电脑"
               : s->route == USB_NO       ? "USB 网口没有默认路由"
                                          : "仅显示 USB 网口，未测试互联网";
    }
    if(usb_managed(m) && usb_toggle_label(m)) {
        usb_detail_actions();
        return;
    }
    ui_text_at(setting_ui.body, note, base_font_14, MUTED, LV_ALIGN_TOP_LEFT, 136, 138);
    lv_obj_t * button = ui_box(setting_ui.body, 425, 130, 99, 40, 9, PANEL);
    ui_key_face(button, "R", base_font_14, 8, 9, 28);
    ui_text_at(button, "刷新", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 46, 0);
    ui_clickable(button, ui_click_key, NAV_SCAN);
}

void usb_info_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const usb_info_t * s       = &m->data.usb_info;
    const char * status        = m->data.usb_refresh                            ? "正在刷新…"
                                 : m->usb.refresh_ms && s->mode == USB_OBSERVED ? "已刷新"
                                 : !m->usb.detail && s->mode == USB_OBSERVED
                                     ? (m->backend->stage ? "每 3 秒自动刷新" : "只读预览")
                                     : usb_link_label(s);
    if(usb_managed(m) && !m->data.usb_refresh && !m->usb.refresh_ms)
        status = !usb_enabled(m) ? "USB 已关闭" : usb_link_label(s);
    ui_radio_heading("设置  /  USB", status, m->backend->stage ? "只读" : "模拟数据", MUTED);
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(s->link == USB_CONFIGURED ? CONNECTED : MUTED), 0);
    if(m->usb.detail) {
        detail(m);
        const usb_control_t * c = &m->data.usb_control;
        if(m->usb.error)
            ui_network_status(m->usb.error, 0xff928f);
        else if(c->notice)
            ui_network_status(c->notice, c->failed ? CONNECTED : 0x7addb6);
        return;
    }
    if(m->data.usb_control.failed && m->data.usb_control.notice)
        ui_network_status(m->data.usb_control.notice, 0xff928f);
    ui_pairs_t rows;
    ui_pairs_create(&rows, -1);
    ui_pairs_focus(&rows, m->tile);
    for(int i = 0; i < TILE_COUNT; i++) {
        char scratch[16];
        ui_text_at(rows.line[i], settings_value(m, i, scratch), base_font_16, MUTED, LV_ALIGN_RIGHT_MID, -38, 0);
        ui_text_at(rows.line[i], LV_SYMBOL_RIGHT, &lv_font_montserrat_12, i == m->tile ? WHITE : MUTED,
                   LV_ALIGN_RIGHT_MID, -14, 0);
    }
    lv_label_set_text(setting_ui.hint_enter, "详情");
}
