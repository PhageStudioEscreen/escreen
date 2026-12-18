#include "menus/wlan/controller.h"
#include "menus/wlan/details/action.h"

static const char * label(const settings_wifi_t * w, int id)
{
    (void)id;
    return w->confirm ? "确认忽略" : "忽略网络";
}

static void activate(settings_wifi_t * w, int id)
{
    if(!w->confirm) {
        w->confirm = true;
        return;
    }
    w->confirm = false;
    w->backend->forget(&w->state, id);
    if(!w->state.flow.count) {
        w->details = false;
        wifi_rebuild(w, id);
    }
}

const wifi_action_t wifi_forget = {.label = label, .activate = activate};
