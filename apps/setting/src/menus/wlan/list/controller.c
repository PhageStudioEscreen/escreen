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
    bool from_switch     = !w->cursor;
    int selected         = w->cursor > 0 && w->cursor <= w->count ? w->ids[w->cursor - 1] : -1;
    bool busy            = w->state.flow.count != 0;
    int target           = busy ? w->state.flow.id : selected;
    wifi_update_t update = w->backend->poll(&w->state, elapsed_ms);
    if(update == WIFI_SNAPSHOT) {
        wifi_rebuild(w, target);
        if(from_switch) w->cursor = 0;
        /* A background publication can arrive while a detail is open.
         * Never carry a draft or confirmation over to another network. */
        if(busy || !w->cursor || w->ids[w->cursor - 1] != target ||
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
        if(index > w->count) return false;
        w->cursor = index;
    }
    return true;
}

/* Returning false asks the common router to go back to the home page. */
bool settings_wifi_input(settings_wifi_t * w, settings_key_t key)
{
    if(w->password || w->state.flow.count) {
        if(key == NAV_BACK) {
            if(w->password)
                w->password = false;
            else
                w->backend->cancel(&w->state);
        }
        return true;
    }
    if(w->details) {
        wifi_detail_input(w, key);
        return true;
    }
    int scan = w->count + 1;
    int i    = w->cursor;
    /* Browsing the existing snapshot is allowed during a scan. Entering a
     * detail page cancels it, so a refresh cannot change the selected SSID. */
    if(w->state.flow.op == WIFI_SCANNING) {
        if(key == NAV_SCAN) return true;
        if(key == NAV_UP || key == NAV_DOWN) {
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
        w->backend->scan(&w->state);
        if(i == scan) w->cursor = w->count ? 1 : 0;
    } else if(key == NAV_LEFT) {
        /* A scan can reorder the list while focus is on the switch. */
        w->return_id = i && i < scan ? w->ids[i - 1] : -1;
        w->cursor    = 0;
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
