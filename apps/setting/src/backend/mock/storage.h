#pragma once

#include "backend/apps_backend.h"

/* Inspect only the selected app, not all installed resources during startup. */
void mock_apps_measure(app_record_t * app);
bool mock_apps_clear_config(app_record_t * app);
