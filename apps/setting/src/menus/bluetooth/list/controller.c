#include "menus/bluetooth/bluetooth.h"

static int group_of(const bt_device_t * d)
{
    if(d->connected) return BT_ACTIVE;
    if(d->paired) return BT_SAVED;
    return d->visible ? BT_NEARBY : -1;
}

static int row_of(const settings_bt_t * b, int id)
{
    for(int i = 0; i < b->count; i++)
        if(b->rows[i].id == id) return i;
    return -1;
}

static void follow_focus(settings_bt_t * b)
{
    int row = row_of(b, b->focus);
    if(row >= 0) {
        if(row < b->top) b->top = row;
        if(row >= b->top + BT_VISIBLE_ROWS) b->top = row - BT_VISIBLE_ROWS + 1;
    }
    if(b->top > b->count - BT_VISIBLE_ROWS) b->top = b->count - BT_VISIBLE_ROWS;
    if(b->top < 0 || b->focus == BT_REFRESH) b->top = 0;
}

static bool uncommon(const bt_snapshot_t * s, int id)
{
    bt_type_t type = s->devices[id].type;
    return bt_priority(type) == BT_UNCOMMON && !(type == BT_OTHER && s->named[id]);
}

static void add_device(settings_bt_t * b, int id, int group, int first)
{
    const bt_device_t * d = &b->state.devices[id];
    int i                 = b->count++;
    while(i > first) {
        const bt_device_t * prev = &b->state.devices[b->rows[i - 1].id];
        int order                = bt_priority(prev->type) - bt_priority(d->type);
        if(order < 0 || (order == 0 && prev->rssi >= d->rssi)) break;
        b->rows[i] = b->rows[i - 1];
        i--;
    }
    b->rows[i] = (bt_row_t){id, group};
}

static int first_item(const settings_bt_t * b)
{
    for(int i = 0; i < b->count; i++)
        if(b->rows[i].id != BT_EMPTY) return b->rows[i].id;
    return b->state.status == BT_INTERACTIVE && b->state.flow.op == BT_SCANNING ? BT_POWER : BT_REFRESH;
}

void bt_rebuild(settings_bt_t * b)
{
    bool was_empty = !b->device_count;
    b->count = b->device_count = b->uncommon = 0;
    if(!b->state.enabled) {
        if(b->focus != BT_SETTINGS) b->focus = BT_POWER;
        b->return_id = -1;
        b->page      = BT_LIST;
        b->top       = 0;
        return;
    }
    /* Discovery replaces the refresh button with a spinner. Keep Enter
     * safe while empty, then follow the first actual result, not a switch. */
    if(b->state.status == BT_READY && (was_empty || b->state.flow.op == BT_SCANNING) && b->focus == BT_REFRESH)
        b->focus = -1;
    /* Keep paired devices accessible even if offline or of an uncommon type. */
    int total = b->state.count < BT_CAPACITY ? b->state.count : BT_CAPACITY;
    if(b->page == BT_UNCOMMON_LIST) {
        for(int i = 0; i < total; i++) {
            const bt_device_t * d = &b->state.devices[i];
            if(group_of(d) == BT_NEARBY && uncommon(&b->state, i)) add_device(b, i, BT_NEARBY, 0);
        }
        b->uncommon = b->device_count = b->count;
        if(b->focus != BT_REFRESH && row_of(b, b->focus) < 0) b->focus = b->count ? b->rows[0].id : BT_REFRESH;
        follow_focus(b);
        return;
    }
    for(int g = 0; g < BT_GROUPS; g++) {
        int start = b->count;
        for(int i = 0; i < total; i++) {
            const bt_device_t * d = &b->state.devices[i];
            if(group_of(d) != g) continue;
            b->device_count++;
            if(g == BT_NEARBY && uncommon(&b->state, i))
                b->uncommon++;
            else
                add_device(b, i, g, start);
        }
        if(g == BT_NEARBY && b->uncommon) b->rows[b->count++] = (bt_row_t){BT_MORE, g};
        if(start == b->count) b->rows[b->count++] = (bt_row_t){BT_EMPTY, g};
    }
    if((b->focus < BT_CAPACITY || b->focus == BT_MORE) && row_of(b, b->focus) < 0) b->focus = first_item(b);
    /* An address-only advertisement often arrives first. Don't let its
     * synthetic "more" row scroll the first named device off screen. */
    if(b->follow_first && b->focus == BT_MORE) b->focus = first_item(b);
    if(bt_valid_id(&b->state, b->focus)) b->follow_first = false;
    follow_focus(b);
}

bool bt_list_select(settings_bt_t * b, int index)
{
    if(index < 0 || index == BT_EMPTY) return false;
    if(index == BT_POWER || index == BT_SETTINGS) {
        if(b->page != BT_LIST) return false;
        if(row_of(b, b->focus) >= 0) b->return_id = b->focus;
    } else if(row_of(b, index) < 0)
        return false;
    b->focus = index;
    follow_focus(b);
    return true;
}

static void move_in_list(settings_bt_t * b, int delta)
{
    if(!b->count) return;
    int i = row_of(b, b->focus);
    if(i < 0) i = delta > 0 ? -1 : b->count;
    for(int n = 0; n <= b->count; n++) {
        i += delta;
        if(i < 0 || i >= b->count) {
            if(b->state.flow.op != BT_SCANNING) {
                b->focus = BT_REFRESH;
                return;
            }
            i = delta > 0 ? 0 : b->count - 1;
        }
        if(b->rows[i].id != BT_EMPTY) {
            b->focus = b->rows[i].id;
            return;
        }
    }
}

bool bt_list_input(settings_bt_t * b, settings_key_t key)
{
    int focus     = b->focus;
    bool left     = focus == BT_POWER || focus == BT_SETTINGS;
    bool scanning = b->state.flow.op == BT_SCANNING;
    if(scanning && (key == NAV_BACK || (b->state.status == BT_READY && focus == BT_REFRESH && key == NAV_ENTER))) {
        b->backend->cancel(&b->state);
        return true;
    }
    if(b->page == BT_UNCOMMON_LIST && (key == NAV_BACK || key == NAV_LEFT)) {
        b->page  = BT_LIST;
        b->focus = BT_MORE;
        bt_rebuild(b);
        return true;
    }
    if(key == NAV_BACK) return false;
    if(key == NAV_SCAN || (focus == BT_REFRESH && key == NAV_ENTER)) {
        if(b->state.enabled && (!scanning || b->state.status == BT_READY)) {
            b->backend->start(&b->state, BT_SCANNING, -1);
            if(focus == BT_REFRESH && b->count) b->focus = first_item(b);
        }
    } else if(key == NAV_LEFT) {
        if(focus == BT_SETTINGS)
            b->focus = BT_POWER;
        else if(!left) {
            b->return_id = focus;
            b->focus     = BT_POWER;
        }
    } else if(key == NAV_UP || key == NAV_DOWN) {
        int delta = key == NAV_UP ? -1 : 1;
        if(left)
            b->focus = focus == BT_POWER ? BT_SETTINGS : BT_POWER;
        else
            move_in_list(b, delta);
    } else if((left || focus == BT_REFRESH) && key == NAV_RIGHT) {
        if(focus == BT_POWER)
            b->focus = BT_SETTINGS;
        else if(b->state.enabled && b->count)
            b->focus = left && row_of(b, b->return_id) >= 0 ? b->return_id : first_item(b);
    } else if(focus == BT_MORE) {
        b->page  = BT_UNCOMMON_LIST;
        b->top   = 0;
        b->focus = -1;
        bt_rebuild(b);
    } else {
        /* Stopping BlueZ on detail entry invalidates RSSI and can remove
         * a temporary device before the user has a chance to pair. */
        bool stop = b->state.status == BT_READY ? left : focus != BT_SETTINGS;
        if(scanning && stop) b->backend->cancel(&b->state);
        if(focus == BT_POWER) {
            b->backend->power(&b->state, !b->state.enabled);
            bt_rebuild(b);
        } else if(focus == BT_SETTINGS) {
            b->page   = BT_LOCAL;
            b->action = BT_NAME;
        } else if(bt_valid_id(&b->state, focus)) {
            b->detail_parent = b->page;
            b->page          = BT_DETAIL;
            b->action        = bt_default_action(b);
            b->confirm       = false;
        }
    }
    follow_focus(b);
    return true;
}
