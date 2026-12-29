#include "menus/wlan/controller.h"

#include "action.h"

const wifi_action_t * const wifi_actions[WIFI_FORGET + 1] = {
    [WIFI_CONNECT] = &wifi_connect,
    [WIFI_AUTO]    = &wifi_auto_join,
    [WIFI_FORGET]  = &wifi_forget,
};

int wifi_last_action(const settings_wifi_t * w, int id)
{
    if(id == w->state.connected) return WIFI_IP;
    return w->state.saved[id] ? WIFI_FORGET : WIFI_CONNECT;
}

void wifi_detail_input(settings_wifi_t * w, settings_key_t key)
{
    int id = w->ids[w->cursor - 1];
    if(w->editor.open) {
        wifi_ip_input(w, key);
        return;
    }
    if(key == NAV_BACK) {
        if(!w->confirm) w->details = false;
        w->confirm = false;
        return;
    }
    if(key == NAV_SCAN) {
        if(w->state.connected == id && !w->confirm && w->backend->test) w->backend->test(&w->state, id);
        return;
    }
    if(key != NAV_ENTER) {
        int step = key == NAV_LEFT || key == NAV_UP ? -1 : 1;
        if(id == w->state.connected && (key == NAV_UP || key == NAV_DOWN))
            w->action = w->action == WIFI_IP ? WIFI_CONNECT : WIFI_IP;
        else
            w->action = settings_cycle(w->action, wifi_last_action(w, id) + 1, step);
        w->confirm = false;
        return;
    }
    if(w->action == WIFI_IP)
        wifi_ip_open(w, id);
    else
        wifi_actions[w->action]->activate(w, id);
}
