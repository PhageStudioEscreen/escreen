#pragma once

#include "core/page.h"

enum { BATTERY_LEVEL, BATTERY_CHARGING, BATTERY_WARNING, BATTERY_SAVER, BATTERY_READ_ONLY = -1 };

/* The meter and the label always describe the same (possibly coarse)
 * reading. -1 means absent, not an empty battery. */
int battery_level(const settings_model_t * m);
const char * battery_level_text(const settings_model_t * m, char scratch[16]);
const char * battery_charge_text(const settings_model_t * m);
bool battery_warning_active(const settings_model_t * m);
bool battery_set_warning(settings_model_t * m, int preset);
