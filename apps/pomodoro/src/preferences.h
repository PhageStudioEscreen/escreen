#pragma once

#include "pomodoro.h"

int today(void);
void load_preferences(pomodoro_t * timer);
bool save_preferences(const preferences_t * prefs);
bool save_count(const pomodoro_t * timer);
