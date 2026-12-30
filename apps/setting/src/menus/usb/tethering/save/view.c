#include "menus/usb/view.h"

static lv_obj_t * hint;

void usb_edit_feedback(const char * error)
{
    lv_label_set_text(hint, error ? error : "输入数字和点，按 Enter 确认");
    lv_obj_set_style_text_color(hint, lv_color_hex(error ? 0xff928f : MUTED), 0);
}

static void action(int id, int x, const char * label, bool enabled)
{
    lv_obj_t * button = ui_box(setting_ui.body, x, USB_BUTTON_Y, USB_COL_WIDTH, USB_BUTTON_H, 9, 0x202128);
    if(setting_ui.model.usb.focus == id) ui_radio_focus(button, 9);
    ui_center(button, label, base_font_14, WHITE, 0, 0);
    if(enabled)
        ui_clickable(button, ui_click_item, id);
    else
        lv_obj_set_style_opa(button, LV_OPA_50, 0);
}

void usb_actions_show(void)
{
    const settings_usb_t * u = &setting_ui.model.usb;
    if(u->editing) {
        lv_obj_t * button = ui_box(setting_ui.body, USB_COL_LEFT, USB_BUTTON_Y, 402, USB_BUTTON_H, 9, 0x202128);
        hint              = ui_center(button, "", base_font_14, WHITE, 0, 0);
        usb_edit_feedback(u->error);
        ui_clickable(button, ui_click_key, NAV_ENTER);
        return;
    }
    const settings_model_t * m = &setting_ui.model;
    action(USB_SAVE, USB_COL_LEFT, usb_managed(m) ? "应用并试用" : "保存", usb_config_action(m, USB_SAVE));
    action(USB_TEST, USB_COL_RIGHT, usb_managed(m) ? "测试连接" : "测试", usb_config_action(m, USB_TEST));
}
