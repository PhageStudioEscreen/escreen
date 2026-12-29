#pragma once

#include "backend/wifi_backend.h"

extern const wifi_backend_t device_wifi_backend;

/* Private values, never pointers into a control datagram. */
typedef enum { AP_UNKNOWN, AP_OPEN, AP_WEP, AP_WPA, AP_WPA2, AP_SAE, AP_MIXED, AP_ENTERPRISE, AP_OWE } wlan_security_t;

typedef struct
{
    uint8_t raw[32], length;
    wlan_security_t security;
    unsigned frequency;
    int dbm;
    char name[33];
} wlan_ap_t;

typedef struct
{
    wlan_ap_t ap[WIFI_CAPACITY], retained;
    int count;
    bool truncated;
} wlan_results_t;

bool wlan_same(const wlan_ap_t * a, const wlan_ap_t * b);
bool wlan_parse_ap(wlan_ap_t * ap, const char * ssid, const char * flags, int frequency, int level);
void wlan_insert(wlan_results_t * results, const wlan_ap_t * ap);
settings_network_t wlan_network(const wlan_ap_t * ap);
