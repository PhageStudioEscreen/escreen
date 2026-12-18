#pragma once

#include "menus/wlan/wlan.h"

typedef struct
{
    const char * (*label)(const settings_wifi_t * w, int id);
    void (*activate)(settings_wifi_t * w, int id);
} wifi_action_t;

extern const wifi_action_t wifi_connect, wifi_auto_join, wifi_forget;
extern const wifi_action_t * const wifi_actions[WIFI_FORGET + 1];
