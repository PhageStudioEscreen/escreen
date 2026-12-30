#include "menus/usb/view.h"

#include <stdio.h>
#include <string.h>

static lv_obj_t * countdown;

static void button(int x, int y, int width, int id, const char * text, bool focus)
{
    lv_obj_t * line = ui_box(setting_ui.body, x, y, width, 39, 10, PANEL);
    if(focus) ui_radio_focus(line, 10);
    ui_center(line, text, base_font_16, focus ? WHITE : MUTED, 0, 0);
    ui_clickable(line, ui_click_item, id);
}

void usb_detail_actions(void)
{
    const settings_model_t * m = &setting_ui.model;
    bool edit                  = m->tile == USB_SHARE && usb_network_enabled(m);
    bool toggle                = !edit || m->usb.toggle_focus;
    button(122, 132, edit ? 139 : 297, USB_TOGGLE, usb_toggle_label(m), toggle);
    if(edit) button(268, 132, 151, USB_CONFIG, "网络配置", !toggle);
    lv_label_set_text(setting_ui.hint_enter, toggle ? "切换" : "配置");
    lv_obj_t * refresh = ui_box(setting_ui.body, 426, 132, 98, 39, 10, PANEL);
    ui_key_face(refresh, "R", base_font_14, 8, 8, 27);
    ui_text_at(refresh, "刷新", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 45, 0);
    ui_clickable(refresh, ui_click_key, NAV_SCAN);
}

bool usb_trial_refresh(void)
{
    const usb_control_t * c = &setting_ui.model.data.usb_control;
    if(c->phase != USB_TRYING || !countdown) return false;
    lv_label_set_text_fmt(countdown, "%u 秒后自动恢复", (unsigned)((c->remaining_ms + 999) / 1000));
    return true;
}

static void report(const usb_control_t * c)
{
    static const struct
    {
        const char *title, *hint;
    } messages[]   = {[USB_REACHABLE]   = {"USB 网络连接正常", "网关、域名解析和互联网测试通过"},
                      [USB_NO_LINK]     = {"USB 连接已断开", "请重新连接数据线后再测试"},
                      [USB_NO_GATEWAY]  = {"无法连接电脑网关", "请检查电脑共享和 USB 网卡地址"},
                      [USB_NO_DNS]      = {"域名解析失败", "网关可达，请检查 DNS 服务器地址"},
                      [USB_NO_INTERNET] = {"无法连接互联网", "请检查电脑是否已联网并开启共享"},
                      [USB_TIMEOUT]     = {"连接超时", "请检查电脑共享设置后重试"}};
    bool ok        = c->result == USB_REACHABLE;
    lv_obj_t * box = ui_box(setting_ui.body, 122, 0, 402, 123, 11, PANEL);
    ui_center(box, messages[c->result].title, base_font_20, ok ? 0x7addb6 : 0xff928f, 0, -16);
    ui_center(box, messages[c->result].hint, base_font_14, MUTED, 0, 16);
    if(c->saved) ui_network_status("配置已保存", 0x7addb6);
    button(122, 132, 402, USB_DISMISS, "返回", true);
    lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(setting_ui.hint_enter, "返回");
}

void usb_management_show(void)
{
    const settings_model_t * m = &setting_ui.model;
    const settings_usb_t * u   = &m->usb;
    const usb_control_t * c    = &m->data.usb_control;
    bool testing               = c->phase == USB_TESTING || c->phase == USB_REPORT;
    ui_radio_heading(testing ? "USB  /  网络测试" : "USB  /  配置试用", "", "模拟数据", MUTED);
    if(c->phase == USB_REPORT) {
        report(c);
        return;
    }
    if(c->phase == USB_APPLYING || testing) {
        ui_footer(false, true);
        lv_label_set_text(setting_ui.hint_back, testing && c->saved ? "跳过" : "取消");
        if(testing && c->saved) ui_network_status("配置已保存", 0x7addb6);
        lv_obj_t * box = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 12, PANEL);
        lv_obj_align(ui_radio_spinner_create(box, 26), LV_ALIGN_CENTER, 0, -39);
        ui_center(box,
                  testing     ? "正在测试 USB 网络"
                  : c->rebind ? "正在切换 USB 功能"
                              : "正在应用网络地址",
                  base_font_18, WHITE, 0, 3);
        ui_center(box,
                  testing     ? "只测试电脑共享的网络，不使用 WLAN"
                  : c->rebind ? "请保持数据线连接"
                              : "不会中断其他 USB 功能",
                  base_font_14, MUTED, 0, 34);
        return;
    }
    bool trial       = c->phase == USB_TRYING;
    bool right       = trial ? u->keep : u->prompt == USB_ASK_START;
    lv_obj_t * panel = ui_box(setting_ui.body, 122, 0, 402, 124, 11, PANEL);
    char text[100];
    if(usb_configuring(u)) {
        const usb_network_t * net     = trial ? &c->candidate.network : &u->draft;
        const char * names[IP_FIELDS] = {"本机 IP", "网关", "掩码", "DNS"};
        int field                     = IP_ADDRESS;
        unsigned changes              = 0;
        for(int i = 0; i < IP_FIELDS; i++) {
            if(!strcmp(net->value[i], m->data.usb_network.value[i])) continue;
            if(!changes) field = i;
            changes++;
        }
        snprintf(text, sizeof(text), "%s  ·  %s  %s", usb_protocol(net->mode), names[field], net->value[field]);
        if(changes > 1) lv_label_set_text_fmt(setting_ui.status, "%u 项地址更改", changes);
    } else
        snprintf(text, sizeof(text), "%s", usb_toggle_label(m));
    ui_center(panel, trial ? "保留这次更改？" : "切换 USB 功能？", base_font_20, WHITE, 0, -35);
    ui_center(panel, text, base_font_16, WHITE, 0, -1);
    if(trial) {
        countdown = ui_center(panel, "", base_font_14, CONNECTED, 0, 32);
        lv_obj_null_on_delete(&countdown);
        usb_trial_refresh();
    } else {
        const char * note = m->tile == USB_POWER && usb_enabled(m) ? "关闭后调试、文件传输和共享将停止"
                            : m->tile == USB_DEBUG && settings_number(m, KEY_USB_ADB) ? "关闭调试会断开当前调试连接"
                            : m->tile == USB_SHARE && !usb_configuring(u) && usb_network_enabled(m)
                                ? "电脑共享网络将停止，USB 会短暂断开"
                                : "USB 将短暂断开，切换后可撤销";
        ui_center(panel, note, base_font_14, CONNECTED, 0, 32);
    }
    button(122, 132, 198, trial ? USB_RESTORE : USB_ASK_CANCEL, trial ? "恢复原配置" : "取消", !right);
    button(326, 132, 198, trial ? USB_ACCEPT : USB_ASK_START, trial ? "保留更改" : "开始试用", right);
    lv_label_set_text(setting_ui.hint_enter, "确认");
    lv_label_set_text(setting_ui.hint_back, trial ? "恢复" : "取消");
}
