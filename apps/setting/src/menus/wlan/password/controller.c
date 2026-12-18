#include "menus/wlan/controller.h"

#include <string.h>

bool settings_wifi_submit_password(settings_wifi_t * w, const char * password)
{
    if(!w->password || !password) return false;
    size_t length = strlen(password);
    if(length < WIFI_PASSWORD_MIN || length > WIFI_PASSWORD_MAX) return false;
    w->password = false;
    w->backend->join(&w->state, w->ids[w->cursor - 1], password);
    return true;
}
