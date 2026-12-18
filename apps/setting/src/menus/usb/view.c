#include "menus/usb/view.h"
#include "status/option.h"

#include <stdio.h>

static bool input(settings_key_t key)
{
    settings_usb_t * u = &setting_ui.model.usb;
    if(u->flow.count) return key != NAV_BACK;
    if(!u->editing || key == NAV_BACK) return false;
    if(key == NAV_ENTER && setting_ui.text_input) {
        if(usb_submit_ip(u, lv_textarea_get_text(setting_ui.text_input)))
            setting_ui.dirty = true;
        else
            usb_edit_feedback(u->error);
    }
    return true;
}

static bool text_key(uint32_t key)
{
    return setting_ui.model.usb.editing && ui_radio_text_key(key, true);
}

static bool refresh(void)
{
    /* A backend publication must not recreate a live text field. */
    return setting_ui.model.usb.editing || usb_progress_update();
}

static void row(lv_obj_t * group, int id, int y)
{
    const settings_model_t * m = &setting_ui.model;
    bool selected              = m->usb.focus == id;
    lv_obj_t * line            = ui_box(group, 0, y, 402, 41, 0, PANEL);
    if(selected)
        ui_radio_focus(line, 10);
    else if(y && m->usb.focus != id - 1)
        ui_box(line, 13, 0, 376, 1, 0, 0x303136);
    ui_clickable(line, ui_click_item, id);
    if(id == USB_CONFIG) {
        const usb_network_t * net = &m->data.usb_network;
        char detail[40];
        snprintf(detail, sizeof(detail), "%s  ·  %s", usb_platform(net->mode), net->value[IP_ADDRESS]);
        ui_text_at(line, "网络配置", base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        ui_text_at(line, detail, base_font_14, MUTED, LV_ALIGN_RIGHT_MID, -36, 0);
        ui_text_at(line, LV_SYMBOL_RIGHT, &lv_font_montserrat_12, selected ? WHITE : MUTED, LV_ALIGN_RIGHT_MID, -15, 0);
    } else {
        settings_item_t item = settings_item(m, id);
        ui_text_at(line, item.label, base_font_16, WHITE, LV_ALIGN_LEFT_MID, 14, 0);
        ui_radio_switch(line, settings_number(m, item.key), 22, 165, 0);
    }
}

static void show(void)
{
    const settings_model_t * m = &setting_ui.model;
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
    /* Cable presence is not a test of the internet connection. */
    lv_obj_t * cable = ui_box(setting_ui.body, 12, 148, 102, 23, 0, NO_FILL);
    lv_obj_t * label = ui_center(cable, "", base_font_14, MUTED, 0, 0);
    lv_label_set_text_fmt(label, "USB %s", usb_status(m));
    if(m->write_failed)
        ui_network_status(m->usb.focus == USB_POWER ? "无法关闭 USB，请重试" : "设置未保存", 0xff928f);
    else if(m->usb.timed_out || m->data.usb_ping.state != NET_PING_IDLE)
        usb_network_status_show();
    else {
        int active = 0;
        for(int i = USB_DEBUG; i <= USB_SHARE; i++) active += settings_number(m, settings_item(m, i).key) != 0;
        lv_label_set_text_fmt(setting_ui.status, "已开启 %d 项", active);
    }
    lv_obj_t * top = ui_box(setting_ui.body, 122, 0, 402, 82, 10, PANEL);
    lv_obj_set_style_clip_corner(top, true, 0);
    row(top, USB_DEBUG, 0);
    row(top, USB_TRANSFER, 41);
    lv_obj_t * bottom = ui_box(setting_ui.body, 122, 89, 402, usb_can_configure(m) ? 82 : 41, 10, PANEL);
    lv_obj_set_style_clip_corner(bottom, true, 0);
    row(bottom, USB_SHARE, 0);
    if(usb_can_configure(m)) row(bottom, USB_CONFIG, 41);
}

const settings_view_t usb_view = {.input = input, .text_key = text_key, .refresh = refresh, .show = show};
