#include "menus/bluetooth/bluetooth.h"

bool bt_audio_selectable(const settings_bt_t * b)
{
    return b->backend && b->backend->set_audio_output && bt_can_play(&b->state, b->focus);
}

void bt_audio_toggle(settings_bt_t * b)
{
    if(!bt_audio_selectable(b)) return;
    int output = b->state.audio_output == b->focus ? BT_SYSTEM_AUDIO : b->focus;
    bt_use_output(b, output);
}

int bt_output_id(const settings_bt_t * b)
{
    int id = b->state.audio_output;
    return bt_can_play(&b->state, id) ? id : BT_SYSTEM_AUDIO;
}

bool bt_use_output(settings_bt_t * b, int id)
{
    if(id != BT_SYSTEM_AUDIO && !bt_can_play(&b->state, id)) return false;
    if(b->state.audio_output == id) return true;
    if(!b->backend || !b->backend->set_audio_output) return bt_output_id(b) == id;
    b->backend->set_audio_output(&b->state, id);
    return b->state.audio_output == id;
}

const char * bt_output_name(const settings_bt_t * b)
{
    int output = bt_output_id(b);
    if(output == BT_SYSTEM_AUDIO) return "系统声卡";
    const bt_device_t * device = &b->state.devices[output];
    return bt_device_name(device);
}
