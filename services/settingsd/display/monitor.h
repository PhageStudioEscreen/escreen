#pragma once
#include "activity.h"

/* An optional activity hint, never an independent authorization to blank. */
void monitor_update(activity_t * input, int64_t now);
void monitor_close(activity_t * input);
