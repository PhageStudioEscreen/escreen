#pragma once

#include "core/page.h"

typedef struct
{
    uint32_t last, since;
    unsigned session;
    bool played, released;
    uint8_t volume;
    feedback_event_t pending;
} feedback_state_t;

enum { FEEDBACK_RATE = 48000, FEEDBACK_MAX_FRAMES = 2 * FEEDBACK_RATE, VOLUME_SETTLE_MS = 160 };
feedback_event_t feedback_take(feedback_state_t * state, settings_model_t * model, bool active, uint32_t now);
bool feedback_allowed(const settings_data_t * data, feedback_event_t event);
void feedback_saved(settings_data_t * data, setting_id_t key, unsigned value);
unsigned feedback_samples(feedback_event_t event, unsigned percent, int16_t * stereo);
bool feedback_in_foreground(void);
void feedback_update(settings_model_t * model, uint32_t now);
void feedback_close(void);
