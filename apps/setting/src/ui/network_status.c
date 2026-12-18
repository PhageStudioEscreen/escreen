#include "ui/radio.h"

const char ui_network_check_note[] = "链接测试可能需要几秒钟";
const char ui_network_offline[]    = "未连接到互联网";

void ui_network_status(const char * text, uint32_t color)
{
    lv_obj_set_style_text_font(setting_ui.status, base_font_14, 0);
    lv_obj_set_style_text_color(setting_ui.status, lv_color_hex(color), 0);
    lv_label_set_text(setting_ui.status, text);
}

void ui_network_result(network_ping_state_t state)
{
    switch(state) {
        case NET_PING_RUNNING: ui_network_status("正在测试", BLUE); break;
        case NET_PING_ONLINE: ui_network_status("已连接", CONNECTED); break;
        case NET_PING_NO_REPLY:
        case NET_PING_UNAVAILABLE: ui_network_status(ui_network_offline, 0xff928f); break;
        case NET_PING_IDLE: break; /* Keep the page's normal heading. */
    }
}
