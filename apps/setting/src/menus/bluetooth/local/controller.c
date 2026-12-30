#include "menus/bluetooth/bluetooth.h"

void bt_local_input(settings_bt_t * b, settings_key_t key)
{
    if(key == NAV_BACK) {
        b->page = BT_LIST;
    } else if(key == NAV_ENTER) {
        if(b->action == BT_NAME) {
            b->name_draft[0] = 0;
            b->page          = BT_EDIT_NAME;
        } else if(b->state.enabled)
            b->backend->discoverable(&b->state, !b->state.discoverable);
    } else if(key != NAV_SCAN && b->state.enabled) {
        b->action = b->action == BT_NAME ? BT_DISCOVERABLE : BT_NAME;
    }
}
