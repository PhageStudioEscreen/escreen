#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Display preferences only. Neither call sets the system clock or controls NTP. */
typedef struct
{
    char epoch[64];
    uint32_t revision;
    char timezone[32]; /* Asia/Shanghai, Asia/Tokyo or Etc/UTC */
    bool hour_24, writable, applied;
} pgs_clock_snapshot_t;

/* Blocking: call on the device worker, never the LVGL thread. Returns "OK" or
 * a stable error. Only consume out on success; applied=false means the saved
 * preferences and the currently active zone are not in sync. */
const char * pgs_clock_read(pgs_clock_snapshot_t * out);
const char * pgs_clock_save(const pgs_clock_snapshot_t * base, const char * timezone_id, bool hour_24,
                            pgs_clock_snapshot_t * out);
