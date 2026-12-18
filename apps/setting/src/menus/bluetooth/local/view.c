#include "menus/bluetooth/view.h"

void bt_local_show(void)
{
    ui_radio_heading("蓝牙  /  本机设置", "", "本机", MUTED);
    lv_label_set_text(setting_ui.hint_enter, setting_ui.model.bt.action == BT_NAME ? "编辑" : "切换");
    bt_name_button();
    bt_discovery_show();
}
