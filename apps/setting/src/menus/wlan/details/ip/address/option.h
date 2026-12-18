#pragma once

#include "menus/wlan/details/ip/field.h"

static const char * address_default(const settings_network_t * net)
{
    return net->ip;
}

static const wifi_ip_field_t address_field = {.label = "IP 地址", .dhcp = address_default};
