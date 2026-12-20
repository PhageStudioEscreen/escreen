#pragma once

#include "core/page.h"

enum { DISPLAY_BRIGHTNESS, DISPLAY_OFF_TIME, DISPLAY_DIM_LEVEL, DISPLAY_DIM_TIME };
enum { DISPLAY_OFF_NEVER = 5, DISPLAY_DIM_NEVER = 8 };

bool display_row_enabled(const settings_model_t * m, int row);
bool display_time_allowed(const settings_model_t * m, int row, unsigned preset);
unsigned display_level(const settings_model_t * m, int row);
bool display_set_level(settings_model_t * m, int row, unsigned value);
int display_next_time(const settings_model_t * m, int row, int direction);
