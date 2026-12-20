#pragma once

#include "core/page.h"

enum { AUDIO_LEVEL, AUDIO_DEVICE, AUDIO_FIRST_SWITCH, AUDIO_SECOND_SWITCH, AUDIO_MUTE };
enum { AUDIO_VISIBLE_ROWS = 4 };

typedef struct
{
    bool mute_focus, picking;
    int focus, count, top;
    uint8_t ids[MIC_SOURCE_COUNT];
    uint64_t input_mask;
} settings_audio_t;

extern const settings_controller_t audio_controller;
settings_audio_t * audio_state(settings_model_t * m);
bool audio_level_enabled(const settings_model_t * m);
bool audio_set_level(settings_model_t * m, unsigned value);
int audio_current_device(const settings_model_t * m);
void audio_devices_open(settings_model_t * m);
bool audio_devices_select(settings_model_t * m, int id);
void audio_devices_input(settings_model_t * m, settings_key_t key);
void audio_devices_refresh(settings_model_t * m);
