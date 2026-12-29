#pragma once
/* Historical include path. The adapter projects typed service data only. */
#include "keyboard_feed.h"
#include "pgs_settings.h"

void keyboard_project(keyboard_frame_t * frame, keyboard_needs_t needs, const pgs_keyboard_t * previous,
                      const pgs_keyboard_t * current);
