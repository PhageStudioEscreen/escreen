#include "menus/bluetooth/bluetooth.h"

bool bt_action_available(const settings_bt_t * b, int action)
{
    if(!bt_valid_id(&b->state, b->focus)) return false;
    const bt_device_t * d = &b->state.devices[b->focus];
    if(action == BT_AUDIO) return bt_audio_selectable(b);
    if(action == BT_UNPAIR) return d->paired;
    return action == BT_PRIMARY && (d->visible || d->connected);
}

int bt_default_action(const settings_bt_t * b)
{
    if(bt_audio_selectable(b)) return BT_AUDIO;
    return bt_action_available(b, BT_PRIMARY) ? BT_PRIMARY : BT_UNPAIR;
}

void bt_detail_input(settings_bt_t * b, settings_key_t key)
{
    const bt_device_t * d = &b->state.devices[b->focus];
    if(key == NAV_BACK) {
        if(!b->confirm) b->page = b->detail_parent;
        b->confirm = false;
    } else if(key == NAV_ENTER && bt_action_available(b, b->action)) {
        if(d->pairing == BT_BROADCAST_ONLY) {
            b->page = b->detail_parent;
        } else if(b->action == BT_AUDIO) {
            bt_audio_toggle(b);
        } else if(b->action == BT_UNPAIR) {
            if(!b->confirm) {
                b->confirm = true;
                return;
            }
            b->confirm = false;
            b->backend->start(&b->state, BT_FORGET, b->focus);
        } else if(d->visible || d->connected) {
            bt_operation_t op = d->connected ? BT_DISCONNECT : d->paired ? BT_CONNECT : BT_PAIR;
            b->backend->start(&b->state, op, b->focus);
        }
    } else if(key != NAV_SCAN && key != NAV_ENTER && d->paired && (d->visible || d->connected)) {
        int step  = key == NAV_LEFT || key == NAV_UP ? -1 : 1;
        b->action = settings_cycle(b->action, 3, step);
        if(b->action == BT_AUDIO && !bt_audio_selectable(b)) b->action = settings_cycle(b->action, 3, step);
        b->confirm = false;
    }
}
