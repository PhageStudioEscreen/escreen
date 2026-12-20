#pragma once

#include "menus/audio/audio.h"

enum {
    SOUND_VOLUME = AUDIO_LEVEL,
    SOUND_OUTPUT = AUDIO_DEVICE,
    SOUND_KEYS   = AUDIO_FIRST_SWITCH,
    SOUND_SYSTEM = AUDIO_SECOND_SWITCH,
    SOUND_MUTE   = AUDIO_MUTE
};
enum { SOUND_LOCAL = BT_CAPACITY, SOUND_DEVICE_ROWS = AUDIO_VISIBLE_ROWS - 1 };

bool sound_set_volume(settings_model_t * m, unsigned value);
int sound_current_output(const settings_model_t * m);
bool sound_output_available(const settings_model_t * m, int id);
bool sound_use_output(settings_model_t * m, int id);
