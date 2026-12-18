#include "menus/bluetooth/view.h"

void bt_power_show(void)
{
    const settings_bt_t * b = &setting_ui.model.bt;
    ui_radio_power(b->state.enabled, b->focus, BT_POWER, BT_SETTINGS);
}
