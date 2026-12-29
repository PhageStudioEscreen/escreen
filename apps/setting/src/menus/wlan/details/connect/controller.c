#include "menus/wlan/details/action.h"

static const char * label(const settings_wifi_t * w, int id)
{
    return w->state.connected == id ? "断开连接" : "连接";
}

static void activate(settings_wifi_t * w, int id)
{
    if(w->state.connected == id)
        w->backend->leave(&w->state, id);
    else if(w->state.observation.unsupported[id])
        w->state.failure = "暂不支持此安全类型";
    else if((!w->state.saved[id] || w->state.observation.reauthenticate[id]) && w->state.networks[id].secure)
        w->password = true;
    else
        w->backend->join(&w->state, id, NULL);
}

const wifi_action_t wifi_connect = {.label = label, .activate = activate};
