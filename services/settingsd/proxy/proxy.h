#pragma once
#include "store.h"
#include "proxy_wire.h"

void proxy_changed(GDBusConnection * bus, const char * epoch, guint revision);
const char * proxy_handle(store_t * store, const char * epoch, bool write, GDBusMethodInvocation * call);
const char * proxy_test(GDBusMethodInvocation * call, const pgs_proxy_config_t * draft);
