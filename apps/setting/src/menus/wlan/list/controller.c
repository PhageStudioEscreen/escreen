#include "menus/wlan/controller.h"

#include <string.h>

static int wifi_cursor_for(const settings_wifi_t * w, int id)
{
    for(int i = 0; i < w->count; i++)
        if(w->ids[i] == id) return i + 1;
    return w->count ? 1 : 0;
}

void wifi_rebuild(settings_wifi_t * w, int keep)
{
    w->count = 0;
    memset(w->group_size, 0, sizeof(w->group_size));
    w->cursor = 0;
    if(!w->state.enabled) {
        w->return_id = -1;
        return;
    }
    if(w->state.connected >= w->state.network_count || w->state.connected >= WIFI_CAPACITY) w->state.connected = -1;
    if(w->state.connected >= 0) {
        w->ids[w->count++]          = w->state.connected;
        w->group_size[WIFI_CURRENT] = 1;
    }
    bool listed[WIFI_CAPACITY] = {false};
    for(int group = WIFI_SAVED; group <= WIFI_NEARBY; group++) {
        for(int i = 0; i < w->state.visible_count && i < WIFI_CAPACITY; i++) {
            int id = w->state.visible[i];
            if(id < 0 || id >= w->state.network_count || id >= WIFI_CAPACITY || listed[id]) continue;
            if(id == w->state.connected || w->state.saved[id] != (group == WIFI_SAVED)) continue;
            listed[id]         = true;
            w->ids[w->count++] = id;
            w->group_size[group]++;
        }
    }
    w->cursor = wifi_cursor_for(w, keep);
}

void settings_wifi_init(settings_wifi_t * w, const wifi_backend_t * backend)
{
    *w = (settings_wifi_t){.backend = backend, .return_id = -1};
    if(!backend) return;
    backend->init(&w->state);
    wifi_rebuild(w, w->state.connected);
}

bool settings_wifi_tick(settings_wifi_t * w, uint32_t elapsed_ms)
{
    bool gear                  = w->cursor == WIFI_SETTINGS;
    uint64_t binding           = w->state.observation.binding;
    int original               = w->state.observation.param[w->local.item];
    bool from_switch           = !w->cursor;
    int selected               = w->cursor > 0 && w->cursor <= w->count ? w->ids[w->cursor - 1] : -1;
    wifi_operation_t operation = w->state.flow.op;
    bool busy                  = w->state.flow.count != 0;
    bool managed               = w->state.observation.managed;
    int target                 = busy ? w->state.flow.id : selected;
    bool scanning              = w->state.flow.op == WIFI_SCANNING;
    bool observer              = w->state.observation.status != WLAN_INTERACTIVE;
    uint64_t token =
        observer && target >= 0 && target < w->state.network_count ? w->state.observation.token[target] : 0;
    uint64_t previous    = observer && w->return_id >= 0 && w->return_id < w->state.network_count
                               ? w->state.observation.token[w->return_id]
                               : 0;
    wifi_update_t update = w->backend->poll(&w->state, elapsed_ms);
    if(update == WIFI_SNAPSHOT) {
        if(observer) {
            target       = -1;
            w->return_id = -1;
            for(int i = 0; i < w->state.network_count; i++) {
                if(token && w->state.observation.token[i] == token) target = i;
                if(previous && w->state.observation.token[i] == previous) w->return_id = i;
            }
            from_switch = from_switch && ((w->count && !scanning) || busy);
            if(operation == WIFI_ENABLING && w->state.enabled && !w->state.failure) w->scan_on_ready = true;
        }
        wifi_rebuild(w, target);
        if(gear) {
            w->cursor = WIFI_SETTINGS;
            if(w->local.picking &&
               (w->state.observation.binding != binding || w->state.observation.param[w->local.item] != original ||
                !w->state.enabled || wifi_read_only(&w->state))) {
                w->local.picking = false;
                w->state.failure = "参数已变化，请重新选择";
            }
            return true;
        }
        /* Some providers retain an invisible slot. Its token alone must
         * not transfer focus to the first row chosen by wifi_rebuild. */
        if(from_switch || (token && w->cursor && w->ids[w->cursor - 1] != target)) w->cursor = 0;
        /* A background publication can arrive while a detail is open.
         * Never carry a draft or confirmation over to another network. */
        bool same = w->cursor && w->ids[w->cursor - 1] == target;
        if(managed && w->state.observation.managed && same && busy && w->state.flow.op == WIFI_IDLE) {
            if(operation == WIFI_SET_IP && target == w->state.connected) {
                if(!w->state.failure && wifi_ip_equal(&w->editor.draft, &w->state.ip[target]))
                    w->editor = (wifi_ip_editor_t){0};
                return true;
            }
            if((operation == WIFI_SET_AUTO || operation == WIFI_TEST || w->state.failure) &&
               (!w->editor.open || target == w->state.connected) && w->action <= wifi_last_action(w, target)) {
                w->confirm = false;
                return true;
            }
        }
        if(busy || !same || managed != w->state.observation.managed ||
           (w->editor.open && target != w->state.connected) ||
           (w->details && w->action > wifi_last_action(w, target))) {
            w->details = w->confirm = w->password = false;
            w->editor                             = (wifi_ip_editor_t){0};
        } else if(w->editor.editing || w->password)
            return false;
    }
    return update != WIFI_NO_CHANGE;
}

bool settings_wifi_select(settings_wifi_t * w, int index)
{
    if(index < 0 || w->state.flow.count || w->password) return false;
    if(w->local.open) return wifi_local_select(w, index);
    if(wifi_read_only(&w->state) && w->details && index != WIFI_CONNECT) return false;
    if(w->editor.open) {
        wifi_ip_editor_t * e = &w->editor;
        if(e->confirm) return ip_confirm_select(&e->confirm, index);
        if(e->editing || index > IP_SAVE || (index < IP_FIELDS && !e->draft.manual)) return false;
        e->focus = index;
    } else if(w->details) {
        int id = w->ids[w->cursor - 1];
        if(index > wifi_last_action(w, id)) return false;
        if(index != w->action) w->confirm = false;
        w->action = index;
    } else {
        if(index > w->count && index != WIFI_SETTINGS) return false;
        if((!index || index == WIFI_SETTINGS) && w->cursor > 0 && w->cursor <= w->count)
            w->return_id = w->ids[w->cursor - 1];
        w->cursor = index;
    }
    return true;
}

/* Returning false asks the common router to go back to the home page. */
bool settings_wifi_input(settings_wifi_t * w, settings_key_t key)
{
    w->state.failure = NULL;
    if(wifi_read_only(&w->state)) {
        if(w->details) {
            if(key == NAV_BACK)
                w->details = false;
            else if(key == NAV_ENTER)
                w->state.failure = "无线控制暂不可用";
            return true;
        }
        if(key == NAV_ENTER && !w->cursor) {
            w->state.failure = w->state.enabled ? "无线控制暂不可用" : wifi_status_text(&w->state);
            return true;
        }
        if(key == NAV_SCAN && !w->local.open && !w->state.enabled && w->state.flow.op == WIFI_IDLE) {
            w->backend->scan(&w->state);
            return true;
        }
    }
    if(w->password || w->state.flow.count) {
        if(key == NAV_BACK) {
            if(w->password)
                w->password = false;
            else
                w->backend->cancel(&w->state);
        }
        return true;
    }
    if(w->local.open) {
        wifi_local_input(w, key);
        return true;
    }
    if(w->details) {
        wifi_detail_input(w, key);
        return true;
    }
    int scan = w->count + 1;
    int i    = w->cursor;
    /* Keep Right as the existing shortcut back to a selected network.
     * Up/Down switches between the two left controls, as in Bluetooth. */
    if(i == WIFI_SETTINGS && key == NAV_ENTER) {
        if(w->state.flow.op == WIFI_SCANNING) w->backend->cancel(&w->state);
        w->local = (wifi_local_t){.open = true};
        return true;
    }
    if(i == WIFI_SETTINGS && (key == NAV_LEFT || key == NAV_UP || key == NAV_DOWN || key == NAV_RIGHT)) {
        if(key != NAV_RIGHT)
            w->cursor = 0;
        else if(w->state.enabled)
            w->cursor = w->count ? wifi_cursor_for(w, w->return_id) : scan;
        return true;
    }
    if(!i && (key == NAV_UP || (key == NAV_DOWN && (w->count || !w->state.enabled)) ||
              (key == NAV_RIGHT && !w->state.enabled))) {
        w->cursor = WIFI_SETTINGS;
        return true;
    }
    /* Browsing the existing snapshot is allowed during a scan. Entering a
     * detail page cancels it, so a refresh cannot change the selected SSID. */
    if(w->state.flow.op == WIFI_SCANNING) {
        if(key == NAV_SCAN) return true;
        if(key == NAV_UP || key == NAV_DOWN) {
            if(!w->count) return true;
            w->cursor = key == NAV_UP ? (i <= 1 ? w->count : i - 1) : (i == w->count ? 1 : i + 1);
            return true;
        }
        if(key == NAV_BACK || key == NAV_ENTER || (key == NAV_RIGHT && i > 0 && i < scan))
            w->backend->cancel(&w->state);
        if(key == NAV_BACK) return true;
    }
    if(key == NAV_BACK) return false;
    if(key == NAV_ENTER && !i) {
        w->backend->power(&w->state, !w->state.enabled);
        wifi_rebuild(w, -1);
        w->cursor = 0;
    } else if(!w->state.enabled) {
        return true;
    } else if(key == NAV_SCAN || (i == scan && key == NAV_ENTER)) {
        w->state.scan_focus = i > 0 && i < scan ? w->state.observation.token[w->ids[i - 1]] : 0;
        w->backend->scan(&w->state);
        if(i == scan) w->cursor = w->count ? 1 : 0;
    } else if(key == NAV_LEFT) {
        /* A scan can reorder the list while focus is on the switch. */
        if(i) w->return_id = i < scan ? w->ids[i - 1] : -1;
        w->cursor = 0;
    } else if(key == NAV_UP)
        w->cursor = i <= 1 ? scan : i - 1;
    else if(key == NAV_DOWN)
        w->cursor = i == scan ? 1 : i + 1;
    else if(key == NAV_RIGHT && (!i || i == scan)) {
        w->cursor = wifi_cursor_for(w, !i ? w->return_id : -1);
    } else if(i && i < scan && (key == NAV_ENTER || key == NAV_RIGHT)) {
        w->details = true;
        w->action  = WIFI_CONNECT;
    }
    return true;
}
