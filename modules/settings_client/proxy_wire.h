#pragma once
#include "pgs_proxy.h"
#include "wire.h"

#define PROXY_PATH SETTINGS_OBJECT "/Proxy"
#define PROXY_IFACE SETTINGS_BUS ".Proxy1"
#define PROXY_REPLY "(subusub)"

bool proxy_decode(pgs_proxy_config_t * out, gboolean enabled, guint type, const char * host, guint port);
bool proxy_unpack(GVariant * reply, pgs_proxy_snapshot_t * out);
