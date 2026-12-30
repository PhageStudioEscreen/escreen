#pragma once
#include <stdbool.h>

enum { ALERT_RECOVERY = 5 };
bool alert_enabled(void);
bool alert_toggle(void);
void alert_play(int level);
bool alert_failed(void);
