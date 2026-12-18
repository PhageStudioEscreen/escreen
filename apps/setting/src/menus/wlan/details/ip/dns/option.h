#pragma once

#include "menus/wlan/details/ip/field.h"

static const char * dns_default(const settings_network_t * net)
{
    return net->dns;
}

static const wifi_ip_field_t dns_field = {.label = "DNS 服务器", .dhcp = dns_default};
