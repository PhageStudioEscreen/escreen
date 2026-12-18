#include "menus/usb/view.h"

static void mode(const settings_usb_t * u, int id, usb_mode_t protocol, int x)
{
    lv_obj_t * button = ui_box(setting_ui.body, x, 0, USB_COL_WIDTH, USB_BUTTON_H, 9, PANEL);
    if(u->focus == id) ui_radio_focus(button, 9);
    if(!u->editing) ui_clickable(button, ui_click_item, id);
    bool checked = u->draft.mode == protocol;
    ui_text_at(button, usb_platform(protocol), base_font_14, WHITE, LV_ALIGN_LEFT_MID, 12, 0);
    ui_text_at(button, usb_protocol(protocol), base_font_14, checked ? CONNECTED : MUTED, LV_ALIGN_RIGHT_MID, -33, 0);
    if(checked) ui_text_at(button, LV_SYMBOL_OK, &lv_font_montserrat_12, CONNECTED, LV_ALIGN_RIGHT_MID, -12, 0);
}

void usb_mode_show(const settings_usb_t * u)
{
    mode(u, USB_WINDOWS, USB_RNDIS, USB_COL_LEFT);
    mode(u, USB_MAC_LINUX, USB_ECM, USB_COL_RIGHT);
}
