#pragma once

#include "backend/settings_backend.h"

storage_partition_t platform_capacity(uint64_t blocks, uint64_t free_blocks, uint64_t unit);
void platform_read_partitions(storage_partition_t partitions[PARTITION_COUNT]);

/* Inspect only the selected app, not all installed resources during startup. */
void platform_apps_measure(app_record_t * app);
bool platform_apps_clear_config(app_record_t * app);
