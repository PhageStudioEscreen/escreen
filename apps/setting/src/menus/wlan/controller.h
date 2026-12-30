#pragma once

#include "menus/wlan/wlan.h"

bool wifi_local_select(settings_wifi_t * w, int index);
void wifi_local_input(settings_wifi_t * w, settings_key_t key);
const char * wifi_param_unavailable(const settings_wifi_t * w, wifi_param_t param);
void wifi_rebuild(settings_wifi_t * w, int keep);
int wifi_last_action(const settings_wifi_t * w, int id);
void wifi_detail_input(settings_wifi_t * w, settings_key_t key);
void wifi_ip_open(settings_wifi_t * w, int id);
void wifi_ip_input(settings_wifi_t * w, settings_key_t key);
