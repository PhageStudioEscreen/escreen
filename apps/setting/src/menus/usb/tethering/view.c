#include "menus/usb/view.h"
#include "address/option.h"
#include "gateway/option.h"
#include "mask/option.h"
#include "dns/option.h"

static const char * const labels[IP_FIELDS] = {
    [IP_ADDRESS] = usb_address_label,
    [IP_ROUTER]  = usb_gateway_label,
    [IP_MASK]    = usb_mask_label,
    [IP_DNS]     = usb_dns_label,
};

static void changed(lv_event_t * event)
{
    LV_UNUSED(event);
    usb_edit_feedback(NULL);
}

void usb_config_show(void)
{
    const settings_usb_t * u = &setting_ui.model.usb;
    if(usb_managed(&setting_ui.model) && u->editing) {
        usb_address_show(labels[u->focus - USB_ADDRESS]);
        return;
    }
    ui_radio_heading("USB  /  网络配置", "", usb_managed(&setting_ui.model) ? "模拟数据" : "静态 IPv4", MUTED);
    if(!u->confirm) usb_network_status_show();
    ui_footer(u->editing, false);
    lv_label_set_text(setting_ui.hint_back, u->editing ? "取消" : "返回");
    lv_label_set_text(setting_ui.hint_enter, u->editing             ? "确认"
                                             : u->focus == USB_SAVE ? (usb_managed(&setting_ui.model) ? "试用" : "保存")
                                             : u->focus == USB_TEST   ? "测试"
                                             : u->focus < USB_ADDRESS ? "选用"
                                                                      : "编辑");
    usb_mode_show(u);
    const ui_ipv4_grid_t grid = {
        .first_id = USB_ADDRESS, .focus = u->focus, .editing = u->editing, .manual = true, .changed = changed};
    for(int i = 0; i < IP_FIELDS; i++) ui_ipv4_field(&grid, i, labels[i], u->draft.value[i]);
    usb_actions_show();
    if(u->confirm) ui_ip_confirm_discard(u->confirm);
}
