#pragma once

#include "backend/settings_backend.h"

void mock_read_partitions(storage_partition_t partitions[PARTITION_COUNT]);

/* Inspect only the selected app, not all installed resources during startup. */
void mock_apps_measure(app_record_t * app);
bool mock_apps_clear_config(app_record_t * app);
