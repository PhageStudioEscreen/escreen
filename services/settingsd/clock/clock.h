#pragma once
#include "clock_wire.h"
#include "store.h"

void clock_reload(const store_t * store, GDBusConnection * bus, const char * epoch);
const char * clock_handle(const store_t * store, const char * epoch, bool write, GDBusMethodInvocation * call);
