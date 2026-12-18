#pragma once

#include "menus/wlan/details/ip/field.h"

static const char * mask_default(const settings_network_t * net)
{
    return net->mask;
}

static const wifi_ip_field_t mask_field = {.label = "子网掩码", .dhcp = mask_default};
