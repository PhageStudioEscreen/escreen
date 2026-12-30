#pragma once

#include "backend/wifi_backend.h"
#include <glib.h>

typedef struct
{
    const char * name;
    unsigned index;
    gint * cancel;
} wlan_link_t;

bool wlan_link_present(const wlan_link_t * link);
wifi_tx_power_t wlan_tx_power_read(const wlan_link_t * link, unsigned channel, int mode);
int wlan_param_read(const wlan_link_t * link, wifi_param_t param);
const char * wlan_param_write(const wlan_link_t * link, wifi_param_t param, int expected, int choice);
bool wlan_link_power(const wlan_link_t * link, bool enable, bool start);
void wlan_link_read(const wlan_link_t * link, ipv4_values_t values);
bool wlan_link_clear(const wlan_link_t * link);
const char * wlan_link_configure(const wlan_link_t * link, const wifi_ip_config_t * ip);
network_ping_state_t wlan_link_test(const wlan_link_t * link);
bool wlan_link_owned(const wlan_link_t * link);
bool wlan_prepare_save(const wlan_link_t * link);
