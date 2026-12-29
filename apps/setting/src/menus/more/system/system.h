#pragma once

#include "core/page.h"

enum { SYSTEM_RESET, SYSTEM_RESTART, SYSTEM_LOADER, SYSTEM_ROWS };
/* Keep dialog hit targets distinct from the rows underneath. */
enum { SYSTEM_CANCEL = TILE_COUNT, SYSTEM_PROCEED };

typedef struct
{
    int confirm, job;
    system_result_t result;
} settings_system_t;

/* BusyBox may exit before init actually shuts the device down. */
static inline bool system_reboot_sent(const settings_system_t * s, int row)
{
    return s->result == SYSTEM_DONE && row != SYSTEM_RESET;
}
