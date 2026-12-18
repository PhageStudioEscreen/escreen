#include "menus/bluetooth/view.h"

void bt_audio_button(lv_obj_t * button)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    bool available          = bt_audio_selectable(b);
    bool active             = available && b->state.audio_output == b->focus;
    if(b->action == BT_AUDIO) ui_radio_focus(button, 9);
    if(available) ui_clickable(button, ui_click_item, BT_AUDIO);
    ui_center(button, "播放音乐", base_font_16, available ? WHITE : MUTED, -20, 0);
    ui_radio_switch(button, active, 16, 36, 0);
}
