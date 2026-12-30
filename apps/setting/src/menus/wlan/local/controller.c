#include "menus/wlan/controller.h"

const char * wifi_param_unavailable(const settings_wifi_t * w, wifi_param_t param)
{
    if(wifi_read_only(&w->state)) return "无线控制暂不可用";
    if(!w->state.enabled) return "请先开启 WLAN";
    int value = w->state.observation.param[param];
    if(!w->backend->set_param || value <= 0 || value > wifi_param_count(param)) return "驱动未提供可用值";
    return NULL;
}

bool wifi_local_select(settings_wifi_t * w, int index)
{
    wifi_local_t * local = &w->local;
    if(local->picking) {
        if(index >= wifi_param_count(local->item)) return false;
        local->choice = index;
    } else {
        if(index >= WIFI_PARAMS) return false;
        local->item = index;
    }
    return true;
}

void wifi_local_input(settings_wifi_t * w, settings_key_t key)
{
    wifi_local_t * local = &w->local;
    if(key == NAV_BACK) {
        if(local->picking)
            local->picking = false;
        else
            local->open = false;
    } else if(key == NAV_ENTER) {
        wifi_param_t param = local->item;
        w->state.failure   = wifi_param_unavailable(w, param);
        if(w->state.failure) return;
        int current = w->state.observation.param[param];
        if(!local->picking) {
            local->choice  = current - 1;
            local->picking = true;
        } else {
            local->picking = false;
            if(current != local->choice + 1) w->backend->set_param(&w->state, param, local->choice + 1);
        }
    } else if(key != NAV_SCAN) {
        int step = key == NAV_LEFT || key == NAV_UP ? -1 : 1;
        if(local->picking)
            local->choice = settings_cycle(local->choice, wifi_param_count(local->item), step);
        else
            local->item = settings_cycle(local->item, WIFI_PARAMS, step);
    }
}
