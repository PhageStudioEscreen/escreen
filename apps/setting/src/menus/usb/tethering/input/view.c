#include "menus/usb/view.h"

#include <string.h>

void usb_address_feedback(const char * error)
{
    int id            = setting_ui.model.usb.focus;
    const char * help = id == USB_ADDRESS   ? "屏幕在 USB 网络中的地址"
                        : id == USB_GATEWAY ? "电脑的 USB 网卡地址"
                        : id == USB_MASK    ? "例如 255.255.255.0"
                                            : "可使用提供解析服务的网关";
    ui_network_status(error ? error : help, error ? 0xff928f : MUTED);
}

static void field_event(lv_event_t * e)
{
    if(lv_event_get_code(e) == LV_EVENT_PRESSED)
        setting_ui.replace_text = false;
    else {
        setting_ui.model.usb.invalid_input = false;
        usb_address_feedback(strlen(lv_textarea_get_text(setting_ui.text_input)) > 15 ? "地址最多 15 个字符" : NULL);
    }
}

static void tap(lv_event_t * event)
{
    if(setting_ui.dirty || !setting_ui.text_input) return;
    int key = (int)(intptr_t)lv_event_get_user_data(event);
    if(key)
        usb_text_key(key);
    else {
        setting_ui.replace_text            = false;
        setting_ui.model.usb.invalid_input = false;
        lv_textarea_set_text(setting_ui.text_input, "");
        usb_address_feedback(NULL);
    }
}

void usb_address_show(const char * label)
{
    const settings_usb_t * u = &setting_ui.model.usb;
    ui_footer(true, false);
    lv_label_set_text_fmt(setting_ui.title, "USB  /  %s", label);
    lv_label_set_text(setting_ui.hint_enter, "确定");
    lv_label_set_text(setting_ui.hint_back, "取消");
    lv_obj_t * box = ui_box(setting_ui.body, 12, 0, 512, 43, 10, PANEL);
    ui_radio_focus(box, 10);
    lv_obj_t * edit       = ui_radio_single_line_input(box, 482, 37, base_font_18);
    setting_ui.text_input = edit;
    lv_obj_center(edit);
    lv_obj_set_style_pad_top(edit, 7, 0);
    lv_textarea_set_max_length(edit, 16);
    lv_textarea_set_text(edit, u->draft.value[u->focus - USB_ADDRESS]);
    setting_ui.replace_text = true;
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(edit, field_event, LV_EVENT_VALUE_CHANGED, NULL);
    usb_address_feedback(u->error);
    for(int i = 0; i < 12; i++) {
        int code     = "1234567890."[i];
        char name[2] = {(char)code, 0};
        lv_obj_t * cap =
            ui_box(setting_ui.body, 12 + (i % 4) * 129, 50 + (i / 4) * 41, 125, 38, 8, i < 10 ? PANEL : 0x252731);
        ui_center(cap, code ? name : "清空", base_font_18, code ? WHITE : CONNECTED, 0, 0);
        ui_clickable(cap, tap, code);
    }
}
