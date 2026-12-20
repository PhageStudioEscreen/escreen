#include "menus/bluetooth/bluetooth.h"

/* Retry the original operation and slot, independent of the current focus. */
void bt_progress_input(settings_bt_t * b, settings_key_t key)
{
    const bt_flow_t * f = &b->state.flow;
    if(key == NAV_BACK) {
        b->backend->cancel(&b->state);
    } else if(key == NAV_ENTER && f->waiting && bt_valid_id(&b->state, f->id) &&
              (b->state.simulated || b->state.devices[f->id].pairing == BT_COMPARE)) {
        b->backend->confirm(&b->state);
        b->resumed = true;
    } else if(key == NAV_ENTER && f->failed) {
        int id            = f->id;
        bt_operation_t op = f->op;
        b->backend->cancel(&b->state);
        if(bt_valid_id(&b->state, id)) b->backend->start(&b->state, op, id);
    }
}

bool bt_poll(settings_bt_t * b, uint32_t elapsed_ms)
{
    if(!b->backend || !b->backend->poll) return false;
    bool changed = b->backend->poll(&b->state, elapsed_ms) || b->resumed;
    b->resumed   = false;
    return changed;
}
