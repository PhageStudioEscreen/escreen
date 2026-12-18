#include "settings_model.h"

#include <stdio.h>

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    const settings_bt_t * b = &m->bt;
    if(!b->backend) return "不可用";
    if(!b->state.enabled) return "已关闭";
    int count = 0;
    for(int i = 0; i < b->state.count && i < BT_CAPACITY; i++) count += b->state.devices[i].connected;
    if(!count) return "未连接";
    snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%d 台已连接", count);
    return scratch;
}

static void init(settings_model_t * m)
{
    settings_bt_t * b = &m->bt;
    b->backend        = m->backend->bluetooth;
    if(b->backend) b->backend->init(&b->state);
}

static void enter(settings_model_t * m)
{
    settings_bt_t * b = &m->bt;
    b->page           = BT_LIST;
    b->focus = b->return_id = -1;
    b->top                  = 0;
    b->expanded             = false;
    bt_rebuild(b);
}

static bool select_item(settings_model_t * m, int index)
{
    settings_bt_t * b = &m->bt;
    if(!b->backend || b->state.flow.count || b->page == BT_EDIT_NAME) return false;
    if(b->page == BT_LIST) return bt_list_select(b, index);
    if(b->page == BT_LOCAL) {
        if(index != BT_NAME && !(index == BT_DISCOVERABLE && b->state.enabled)) return false;
        b->action = index;
        return true;
    }
    if(!bt_action_available(b, index)) return false;
    if(b->action != index) b->confirm = false;
    b->action = index;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_bt_t * b = &m->bt;
    if(!b->backend) return key != NAV_BACK;
    const bt_flow_t * f = &b->state.flow;
    if(f->count) {
        if(key == NAV_BACK) {
            b->backend->cancel(&b->state);
        } else if(key == NAV_ENTER && f->waiting && bt_valid_id(&b->state, f->id) &&
                  (b->state.simulated || b->state.devices[f->id].pairing == BT_COMPARE)) {
            b->backend->confirm(&b->state);
            b->resumed = true;
        } else if(key == NAV_ENTER && f->failed) {
            b->backend->cancel(&b->state);
            bt_detail_input(b, NAV_ENTER);
        }
        return true;
    }
    if(b->page == BT_EDIT_NAME) {
        if(key == NAV_BACK) b->page = BT_LOCAL;
    } else if(b->page == BT_LOCAL)
        bt_local_input(b, key);
    else if(b->page == BT_DETAIL)
        bt_detail_input(b, key);
    else
        return bt_list_input(b, key);
    if(b->page == BT_LIST) bt_rebuild(b);
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_bt_t * b = &m->bt;
    if(!b->backend) return false;
    const bt_flow_t * f = &b->state.flow;
    int target          = f->id;
    bool busy           = f->count && f->step < f->count;
    bool changed        = b->backend->poll(&b->state, elapsed_ms);
    if(!changed && !b->resumed) return false;
    b->resumed = false;
    /* A scan may complete under the local settings page. Do not recreate
     * the editor (and lose its unsaved text); rebuild on return instead. */
    if(b->page == BT_EDIT_NAME) return false;
    if(b->page == BT_LOCAL && !b->state.enabled) b->action = BT_NAME;
    if(f->count && f->op != BT_DISABLE && !bt_valid_id(&b->state, f->id)) {
        b->backend->cancel(&b->state);
        b->page    = BT_LIST;
        b->focus   = -1;
        b->confirm = false;
    } else if(busy && f->step == f->count && !f->failed) {
        b->page = BT_LIST;
        /* Show the other active links too, not only the newly linked row. */
        b->top     = 0;
        b->focus   = target < 0 ? BT_POWER : target;
        b->confirm = false;
    }
    if(b->page == BT_DETAIL && !f->count) {
        if(!b->state.enabled || !bt_valid_id(&b->state, b->focus) ||
           (!bt_action_available(b, BT_PRIMARY) && !bt_action_available(b, BT_UNPAIR))) {
            b->page    = BT_LIST;
            b->confirm = false;
        } else if(!bt_action_available(b, b->action)) {
            b->action  = bt_default_action(b);
            b->confirm = false;
        }
    }
    if(b->page == BT_LIST) bt_rebuild(b);
    return true;
}

static const settings_controller_t controller = {
    .init = init, .enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t bluetooth_page = {
    .title = "蓝牙", .icon = "bluetooth", .summary = summary, .controller = &controller};
