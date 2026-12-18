#pragma once

#include <stdbool.h>
#include <string.h>

/* Static fields shared by the two adapters. DHCP is a WLAN-only choice. */
enum { IP_ADDRESS, IP_ROUTER, IP_MASK, IP_DNS, IP_FIELDS };
typedef char ipv4_values_t[IP_FIELDS][16];

static inline bool ipv4_values_equal(const ipv4_values_t a, const ipv4_values_t b)
{
    for(int i = 0; i < IP_FIELDS; i++)
        if(strcmp(a[i], b[i])) return false;
    return true;
}
