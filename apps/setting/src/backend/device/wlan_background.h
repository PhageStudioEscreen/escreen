#pragma once

#include "backend/device/wlan_link.h"

#define WLAN_RADIO_HOLD "/run/pgs-radio/wlan.hold"
#define WLAN_RADIO_LOCK "/run/pgs-radio/wlan.lock"

/* A positive value identifies a managed lease, zero means no client, and
 * a negative value means another owner or an ambiguous process. */
int wlan_lease_owner(void);
bool wlan_stop_stale_dhcp(const wlan_link_t * link, int expected_pid);
bool wlan_background_dhcp(const wlan_link_t * link);
