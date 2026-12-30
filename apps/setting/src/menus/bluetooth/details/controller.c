#include "menus/bluetooth/bluetooth.h"

bool bt_action_available(const settings_bt_t * b, int action)
{
    if(!bt_valid_id(&b->state, b->focus)) return false;
    const bt_device_t * d = &b->state.devices[b->focus];
    if(b->state.status == BT_READY) {
        if(action == BT_RECONNECT) return d->paired && b->backend && b->backend->reconnect;
        if(action == BT_PRIMARY) return d->retry != BT_RETRY_BUSY && (d->visible || d->connected || d->paired);
        return action == BT_UNPAIR && d->paired;
    }
    if(action == BT_AUDIO) return bt_audio_selectable(b);
    if(action == BT_UNPAIR) return d->paired;
    return action == BT_PRIMARY && (d->visible || d->connected);
}

int bt_default_action(const settings_bt_t * b)
{
    if(bt_action_available(b, BT_AUDIO)) return BT_AUDIO;
    if(!bt_action_available(b, BT_PRIMARY) && bt_action_available(b, BT_RECONNECT)) return BT_RECONNECT;
    return bt_action_available(b, BT_PRIMARY) ? BT_PRIMARY : BT_UNPAIR;
}

static void begin(settings_bt_t * b, bt_operation_t operation)
{
    if(b->state.flow.op == BT_SCANNING) b->backend->cancel(&b->state);
    b->backend->start(&b->state, operation, b->focus);
}

void bt_detail_input(settings_bt_t * b, settings_key_t key)
{
    const bt_device_t * d = &b->state.devices[b->focus];
    if(b->state.status == BT_READY && b->confirm) {
        if(key == NAV_BACK || key == NAV_ENTER) {
            b->confirm = false;
            if(key == NAV_ENTER && b->accept && d->paired) begin(b, BT_FORGET);
            b->accept = false;
        } else if(key == NAV_LEFT || key == NAV_RIGHT)
            b->accept = key == NAV_RIGHT;
        return;
    }
    if(key == NAV_BACK) {
        if(!b->confirm) b->page = b->detail_parent;
        b->confirm = false;
    } else if(key == NAV_ENTER && bt_action_available(b, b->action)) {
        if(d->pairing == BT_BROADCAST_ONLY && b->action == BT_PRIMARY && !d->connected) {
            b->page = b->detail_parent;
        } else if(b->action == BT_RECONNECT) {
            b->backend->reconnect(&b->state, b->focus, d->retry == BT_RETRY_OFF);
        } else if(b->action == BT_AUDIO) {
            bt_audio_toggle(b);
        } else if(b->action == BT_UNPAIR) {
            if(!b->confirm) {
                b->accept  = false;
                b->confirm = true;
                return;
            }
            b->confirm = false;
            begin(b, BT_FORGET);
        } else if(d->visible || d->connected || (b->state.status == BT_READY && d->paired)) {
            bt_operation_t op = d->connected ? BT_DISCONNECT : d->paired ? BT_CONNECT : BT_PAIR;
            begin(b, op);
        }
    } else if(key != NAV_SCAN && key != NAV_ENTER && d->paired &&
              (d->visible || d->connected || b->state.status == BT_READY)) {
        int step      = key == NAV_LEFT || key == NAV_UP ? -1 : 1;
        int middle    = b->state.status == BT_READY ? BT_RECONNECT : BT_AUDIO;
        int actions[] = {BT_PRIMARY, middle, BT_UNPAIR};
        int index     = b->action == middle ? 1 : b->action == BT_UNPAIR ? 2 : 0;
        do {
            index = settings_cycle(index, 3, step);
        } while(!bt_action_available(b, actions[index]));
        b->action  = actions[index];
        b->confirm = false;
    }
}
