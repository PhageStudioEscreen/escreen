#include "menus/usb/view.h"
#include "status/option.h"

#include <stdio.h>

/* The cable and internet can have different states. Keep the cable at the
 * right edge of the list header, with any test result beside it. */
static lv_obj_t * cable;

static void reset(void)
{
    lv_obj_add_flag(cable, LV_OBJ_FLAG_HIDDEN);
}

static void create(lv_obj_t * root)
{
    LV_UNUSED(root);
    cable = ui_text_at(lv_obj_get_parent(setting_ui.status), "", base_font_14, MUTED, LV_ALIGN_RIGHT_MID, 0, 0);
    reset();
}

static void list_status(const settings_model_t * m)
{
    network_ping_state_t result = m->usb.timed_out ? NET_PING_NO_REPLY : m->data.usb_ping.state;
    if(m->write_failed)
        ui_network_status(m->usb.focus == USB_POWER ? "无法关闭 USB，请重试" : "设置未保存", 0xff928f);
    else if(!usb_network_enabled(m) || result == NET_PING_IDLE) {
        lv_label_set_text_fmt(setting_ui.status, "USB %s", usb_status(m));
        return;
    } else if(result == NET_PING_ONLINE)
        ui_network_status("互联网已连接", CONNECTED);
    else
        ui_network_result(result);

    lv_label_set_text_fmt(cable, "·   USB %s", usb_status(m));
    lv_obj_remove_flag(cable, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align_to(setting_ui.status, cable, LV_ALIGN_OUT_LEFT_MID, -12, 0);
}

static bool input(settings_key_t key)
{
    settings_usb_t * u = &setting_ui.model.usb;
    if(u->flow.count) return key != NAV_BACK;
    if(!u->editing || key == NAV_BACK) return false;
    if(key == NAV_ENTER && setting_ui.text_input) {
        if(usb_submit_ip(u, lv_textarea_get_text(setting_ui.text_input))) {
            setting_ui.model.data.feedback = FEEDBACK_KEY;
            setting_ui.dirty               = true;
        } else if(usb_managed(&setting_ui.model))
            usb_address_feedback(u->error);
        else
            usb_edit_feedback(u->error);
    }
    return true;
}

bool usb_text_key(uint32_t key)
{
    settings_usb_t * u = &setting_ui.model.usb;
    if(!u->editing || key == LV_KEY_ESC) return false;
    if(usb_managed(&setting_ui.model)) {
        if(key == LV_KEY_BACKSPACE || key == LV_KEY_DEL)
            u->invalid_input = false;
        else if(key > 127 || (key >= ' ' && key != '.' && (key < '0' || key > '9')))
            u->invalid_input = true;
        if(u->invalid_input) {
            usb_address_feedback("仅可输入数字和点，请删除或清空");
            return true;
        }
    }
    return ui_radio_text_key(key, true);
}

static bool refresh(void)
{
    /* A backend publication must not recreate a live text field. */
    return setting_ui.model.usb.editing || usb_trial_refresh() || usb_progress_update();
}

static void row(lv_obj_t * group, int id, int y)
{
    const settings_model_t * m = &setting_ui.model;
    bool enabled               = id != USB_CONFIG || usb_can_configure(m);
    bool selected              = enabled && m->usb.focus == id;
    lv_obj_t * line            = ui_box(group, 0, y, 402, 41, 0, PANEL);
    if(selected)
        ui_radio_focus(line, 10);
    else if(y && m->usb.focus != id - 1)
        ui_box(line, 13, 0, 376, 1, 0, 0x303136);
    if(enabled)
        ui_clickable(line, ui_click_item, id);
    else
        lv_obj_set_style_opa(line, LV_OPA_50, 0);
    if(id == USB_CONFIG) {
        const usb_network_t * net = &m->data.usb_network;
        char detail[40];
        snprintf(detail, sizeof(detail), "%s  ·  %s", usb_platform(net->mode), net->value[IP_ADDRESS]);
        ui_text_at(line, "网络配置", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        ui_text_at(line, detail, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, enabled ? -36 : -14, 0);
        if(enabled)
            ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, selected ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -15,
                       0);
    } else {
        settings_item_t item = settings_item(m, id);
        ui_text_at(line, item.label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        ui_radio_switch(line, settings_number(m, item.key), 22, 165, 0);
    }
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
    if(usb_managed(m) && (m->data.usb_control.phase != USB_IDLE || m->usb.prompt)) {
        usb_management_show();
        return;
    }
    if(usb_managed(m) && usb_configuring(&m->usb)) {
        usb_config_show();
        return;
    }
    if(m->data.usb_info.mode != USB_DEMO) {
        usb_info_show();
        return;
    }
    if(m->usb.flow.count) {
        usb_progress_show();
        return;
    }
    if(usb_configuring(&m->usb)) {
        usb_config_show();
        return;
    }
    bool enabled = usb_enabled(m);
    ui_radio_power(enabled, m->usb.focus, USB_POWER, -1);
    lv_label_set_text(setting_ui.hint_enter, m->usb.focus == USB_POWER    ? (enabled ? "关闭" : "开启")
                                             : m->usb.focus == USB_CONFIG ? "进入"
                                                                          : "切换");
    if(!enabled) {
        lv_obj_add_flag(setting_ui.nav_keys, LV_OBJ_FLAG_HIDDEN);
        ui_network_status(m->write_failed ? "无法开启 USB，请重试" : "", 0xff928f);
        lv_obj_t * off = ui_box(setting_ui.body, 122, 0, 402, BODY_H, 14, PANEL);
        ui_center(off, "USB 已关闭", base_font_18, WHITE, 0, -12);
        ui_center(off, "重新开启后将恢复之前的设置", base_font_14, MUTED, 0, 14);
        return;
    }
    list_status(m);
    lv_obj_t * top = ui_box(setting_ui.body, 122, 0, 402, 82, 10, PANEL);
    lv_obj_set_style_clip_corner(top, true, 0);
    row(top, USB_DEBUG, 0);
    row(top, USB_TRANSFER, 41);
    bool has_config   = m->backend->save_usb_network != NULL;
    lv_obj_t * bottom = ui_box(setting_ui.body, 122, 89, 402, has_config ? 82 : 41, 10, PANEL);
    lv_obj_set_style_clip_corner(bottom, true, 0);
    row(bottom, USB_SHARE, 0);
    if(has_config) row(bottom, USB_CONFIG, 41);
}

const settings_view_t usb_view = {
    .create = create, .reset = reset, .input = input, .text_key = usb_text_key, .refresh = refresh, .show = show};
