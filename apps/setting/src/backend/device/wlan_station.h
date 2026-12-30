#pragma once

#include "backend/device/wlan.h"
#include <glib.h>

/* A command owns the target's original bytes. Never route a completion by
 * screen row or by the daemon's transient network number alone. */
typedef struct
{
    wlan_ap_t ap;
    int id;
    bool automatic;
    wifi_ip_config_t ip;
} wlan_profile_t;

typedef struct
{
    wlan_profile_t entries[WIFI_CAPACITY];
    int count, current;
} wlan_profiles_t;

typedef struct
{
    wifi_operation_t op;
    wlan_ap_t target;
    int profile;
    bool value;
    wifi_param_t param;
    int choice;
    wifi_ip_config_t ip;
    char password[64];
} wlan_command_t;

typedef struct
{
    void * context;
    int (*request)(void *, const char *, char * reply);
    const char * (*configure)(void *, const wifi_ip_config_t *);
    bool (*clear)(void *);
    network_ping_state_t (*test)(void *);
    gint *cancel, *step;
    network_ping_state_t ping;
    bool retry_password;
} wlan_station_t;

bool wlan_profiles_read(wlan_station_t * station, wlan_profiles_t * profiles);
const wlan_profile_t * wlan_profile_find(const wlan_profiles_t * profiles, const wlan_ap_t * ap);
bool wlan_can_join(const wlan_ap_t * ap);
const char * wlan_execute(wlan_station_t * station, const wlan_profiles_t * profiles, wlan_command_t * command);
