#pragma once

#include "tones.h"

/* The latest request replaces any preview. NULL uses the fallback bell. */
void bell_play(const tone_t * tone);
void bell_stop(void);
bool bell_failed(void);
