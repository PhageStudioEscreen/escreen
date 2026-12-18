#pragma once

#include "menus/wlan/wlan.h"

typedef struct
{
    const char * label;
    const char * (*dhcp)(const settings_network_t * net);
} wifi_ip_field_t;

extern const wifi_ip_field_t * const wifi_ip_fields[IP_FIELDS];
