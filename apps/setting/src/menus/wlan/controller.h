#pragma once

#include "menus/wlan/wlan.h"

void wifi_rebuild(settings_wifi_t * w, int keep);
int wifi_last_action(const settings_wifi_t * w, int id);
void wifi_detail_input(settings_wifi_t * w, settings_key_t key);
void wifi_ip_open(settings_wifi_t * w, int id);
void wifi_ip_input(settings_wifi_t * w, settings_key_t key);
