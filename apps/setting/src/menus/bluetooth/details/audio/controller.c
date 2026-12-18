#include "menus/bluetooth/bluetooth.h"

bool bt_audio_selectable(const settings_bt_t * b)
{
    return b->backend && b->backend->set_audio_output && bt_can_play(&b->state, b->focus);
}

void bt_audio_toggle(settings_bt_t * b)
{
    if(!bt_audio_selectable(b)) return;
    int output = b->state.audio_output == b->focus ? BT_SYSTEM_AUDIO : b->focus;
    b->backend->set_audio_output(&b->state, output);
}

const char * bt_output_name(const settings_bt_t * b)
{
    int output = b->state.audio_output;
    if(!bt_can_play(&b->state, output)) return "系统声卡";
    const bt_device_t * device = &b->state.devices[output];
    return bt_device_name(device);
}
