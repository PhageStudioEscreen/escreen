#pragma once

#include "backend/audio_inventory.h"
#include <math.h>

/* ES8311 default softvol: -50..0 dB in half-dB steps. Map the stored
 * percent to amplitude (percent/100)^1.6, then round once to ALSA units.
 * Position 0 is reserved for digital silence. */
static inline long playback_softvol(unsigned percent)
{
    if(!percent) return 0;
    if(percent >= 100) return 100;
    long level = lround(100.0 + 64.0 * log10(percent / 100.0));
    return level > 0 ? level : 1;
}

typedef enum {
    PLAYBACK_CHECKING,
    PLAYBACK_MATCH,
    PLAYBACK_WAIT,
    PLAYBACK_UNSUPPORTED,
    PLAYBACK_DIFFERENT,
    PLAYBACK_FAILED
} playback_status_t;

typedef struct
{
    unsigned volume;
    bool muted;
} playback_target_t;
