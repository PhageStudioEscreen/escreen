#pragma once
#include "wire.h"
#include "pgs_clock.h"
#include <string.h>

#define CLOCK_PATH SETTINGS_OBJECT "/Clock"
#define CLOCK_IFACE SETTINGS_BUS ".Clock1"
#define CLOCK_REPLY "(susbbb)"

static const char * const clock_zones[] = {"Asia/Shanghai", "Asia/Tokyo", "Etc/UTC"};

static inline const char * clock_zone(const char * id)
{
    for(unsigned i = 0; i < G_N_ELEMENTS(clock_zones); ++i)
        if(!g_strcmp0(clock_zones[i], id)) return clock_zones[i];
    return NULL;
}
