#include "settings_model.h"

#include <stdio.h>

const char * bt_status_text(bt_status_t status)
{
    switch(status) {
        case BT_PROBING: return "正在检测蓝牙";
        case BT_SERVICE_DOWN: return "蓝牙服务不可用";
        case BT_NO_ADAPTER: return "蓝牙适配器未就绪";
        case BT_MULTIPLE: return "检测到多个蓝牙适配器";
        case BT_BLOCKED: return "蓝牙已被系统禁用";
        case BT_UNAVAILABLE: return "无法读取蓝牙状态";
        default: return NULL;
    }
}

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    const settings_bt_t * b = &m->bt;
    if(!b->backend) return "开发中";
    if(bt_status_text(b->state.status)) return bt_status_text(b->state.status);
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
    if(!b->backend) return;
    b->page  = BT_LIST;
    b->focus = b->return_id = -1;
    b->top                  = 0;
    b->detail_parent        = BT_LIST;
    b->state.failure        = NULL;
    b->confirm = b->accept = false;
    b->forgotten_ms        = 0;
    b->scan_on_ready       = b->state.status != BT_INTERACTIVE;
    b->follow_first        = b->scan_on_ready;
    bt_rebuild(b);
}

static bool select_item(settings_model_t * m, int index)
{
    settings_bt_t * b      = &m->bt;
    const bt_flow_t * flow = &b->state.flow;
    if(flow->count && flow->waiting && flow->prompt >= BT_MATCH_CODE && (uint32_t)index == flow->challenge) {
        b->accept = true;
        return true;
    }
    if(!b->backend || b->state.flow.count || b->page == BT_EDIT_NAME || b->state.pending ||
       bt_status_text(b->state.status))
        return false;
    if(bt_is_list(b)) return bt_list_select(b, index);
    if(b->page == BT_LOCAL) {
        if(index != BT_NAME && !(index == BT_DISCOVERABLE && b->state.enabled)) return false;
        b->action = index;
        return true;
    }
    if(b->confirm && b->state.status == BT_READY) {
        if(index != BT_CONFIRM_FORGET || !bt_action_available(b, BT_UNPAIR)) return false;
        b->accept = true;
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
    if(!b->backend || bt_status_text(b->state.status)) return key != NAV_BACK;
    if(b->state.pending) return true;
    b->state.failure = NULL;
    b->forgotten_ms  = 0;
    b->scan_on_ready = false;
    if(key != NAV_SCAN)
        b->follow_first = false;
    else if(!b->device_count && b->state.status == BT_READY)
        b->follow_first = true;
    const bt_flow_t * f = &b->state.flow;
    if(f->count) {
        bt_progress_input(b, key);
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
    if(bt_is_list(b)) bt_rebuild(b);
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_bt_t * b = &m->bt;
    if(!b->backend) return false;
    const bt_flow_t * f    = &b->state.flow;
    int target             = f->id;
    bool forgetting        = f->op == BT_FORGET;
    bool busy              = f->count && f->step < f->count;
    bt_snapshot_t * s      = &b->state;
    uint64_t binding       = s->binding;
    uint64_t selected      = bt_valid_id(s, b->focus) ? s->token[b->focus] : 0;
    uint64_t previous      = bt_valid_id(s, b->return_id) ? s->token[b->return_id] : 0;
    bool was_linked        = selected && s->devices[b->focus].connected;
    const char * transport = selected ? s->devices[b->focus].transport : NULL;
    bt_write_t pending     = s->pending;
    s->retain              = selected ? selected : previous;
    uint32_t challenge     = f->challenge;
    bool changed           = bt_poll(b, elapsed_ms);
    if(b->forgotten_ms) {
        b->forgotten_ms = b->forgotten_ms > elapsed_ms ? b->forgotten_ms - elapsed_ms : 0;
        if(!b->forgotten_ms) changed = true;
    }
    if(challenge != f->challenge) b->accept = false;
    if(s->status != BT_INTERACTIVE) {
        if(b->confirm && (!selected || binding != s->binding || s->token[b->focus] != selected ||
                          !s->devices[b->focus].paired || s->devices[b->focus].connected != was_linked))
            b->confirm = b->accept = false;
        if(forgetting && busy && !f->count && !s->failure && binding == s->binding && s->status == BT_READY &&
           selected && s->token[target] != selected)
            b->forgotten_ms = 2200;
        /* A later BlueZ event can resolve an earlier, uncertain connect. */
        if(!busy && b->page == BT_DETAIL && selected && s->token[b->focus] == selected &&
           (s->devices[b->focus].connected != was_linked || s->devices[b->focus].transport != transport))
            s->failure = NULL;
        if(binding != s->binding) {
            b->page  = BT_LIST;
            b->focus = b->return_id = -1;
            b->confirm              = false;
            b->name_draft[0]        = 0;
            b->top                  = 0;
        }
        if(previous && b->return_id >= 0 && s->token[b->return_id] != previous) b->return_id = -1;
        if(selected && b->focus >= 0 && s->token[b->focus] != selected) {
            b->focus   = -1;
            b->confirm = false;
            if(b->page == BT_DETAIL) b->page = b->detail_parent;
        }
        if(b->page == BT_EDIT_NAME && pending == BT_SET_NAME && !s->pending) {
            if(!s->failure) b->page = BT_LOCAL;
            return true;
        }
        if(pending == BT_SET_POWER && !s->pending && s->enabled && !s->failure) b->scan_on_ready = true;
        if(b->scan_on_ready && s->status == BT_READY) {
            b->scan_on_ready = false;
            if(s->enabled && bt_is_list(b) && s->flow.op == BT_IDLE) {
                b->backend->start(s, BT_SCANNING, -1);
                changed = true;
            }
        }
    }
    if(!changed) return false;
    /* A scan may complete under the local settings page. Do not recreate
     * the editor (and lose its unsaved text); rebuild on return instead. */
    if(b->page == BT_EDIT_NAME) return false;
    if(b->page == BT_LOCAL && !b->state.enabled) b->action = BT_NAME;
    if(f->count && f->op != BT_DISABLE && !bt_valid_id(&b->state, f->id)) {
        b->backend->cancel(&b->state);
        b->page    = BT_LIST;
        b->focus   = -1;
        b->confirm = false;
    } else if(busy && f->step == f->count && !f->failed && !s->failure) {
        b->page = BT_LIST;
        /* Show the other active links too, not only the newly linked row. */
        b->top     = 0;
        b->focus   = target < 0 ? BT_POWER : target;
        b->confirm = false;
    }
    if(b->page == BT_DETAIL && !f->count) {
        if(!b->state.enabled || !bt_valid_id(&b->state, b->focus) ||
           (!bt_action_available(b, BT_PRIMARY) && !bt_action_available(b, BT_UNPAIR))) {
            b->page    = b->detail_parent;
            b->confirm = false;
        } else if(!bt_action_available(b, b->action)) {
            b->action  = bt_default_action(b);
            b->confirm = false;
        }
    }
    if(bt_is_list(b)) bt_rebuild(b);
    return true;
}

static const settings_controller_t controller = {
    .init = init, .enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t bluetooth_page = {
    .title = "蓝牙", .icon = "bluetooth", .summary = summary, .controller = &controller};
