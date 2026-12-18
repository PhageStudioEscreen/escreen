#include "menus/bluetooth/view.h"

void bt_forget_button(lv_obj_t * btn, bool selected, bool confirm)
{
    if(selected) ui_radio_focus(btn, 9);
    ui_clickable(btn, ui_click_item, BT_UNPAIR);
    ui_center(btn, confirm ? "确认忽略" : "忽略设备", base_font_16, 0xff928f, 0, 0);
}
