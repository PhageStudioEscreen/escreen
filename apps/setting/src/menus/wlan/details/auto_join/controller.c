#include "menus/wlan/details/action.h"

static const char * label(const settings_wifi_t * w, int id)
{
    (void)w;
    (void)id;
    return "自动加入";
}

static void activate(settings_wifi_t * w, int id)
{
    w->backend->set_auto_join(&w->state, id, !w->state.auto_join[id]);
}

const wifi_action_t wifi_auto_join = {.label = label, .activate = activate};
