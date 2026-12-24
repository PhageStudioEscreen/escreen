#pragma once

#include <stdbool.h>

/* Only an explicit opt-in in the package's hardware policy enables controls. */
bool battery_internal_config(const char * json, const char * model);
