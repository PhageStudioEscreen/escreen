#pragma once

#include "menus/wlan/details/ip/field.h"

static const char * router_default(const settings_network_t * net)
{
    return net->router;
}

static const wifi_ip_field_t router_field = {.label = "路由器", .dhcp = router_default};
