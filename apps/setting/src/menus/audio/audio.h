#pragma once

#include "core/page.h"

enum { AUDIO_LEVEL, AUDIO_DEVICE, AUDIO_FIRST_SWITCH, AUDIO_SECOND_SWITCH, AUDIO_MUTE };
enum { AUDIO_VISIBLE_ROWS = 4 };
typedef enum { TRIAL_IDLE, TRIAL_REQUESTED, TRIAL_PLAYING, TRIAL_DONE, TRIAL_FAILED } audio_trial_t;

typedef struct
{
    bool mute_focus, picking, pcm_detail, diagnostics;
    audio_pcm_t pcm;
    audio_trial_t trial;
    enum { VOLUME_NONE, VOLUME_KEY, VOLUME_RELEASE } preview;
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

const char * audio_card_name(const audio_pcm_t * pcm);
const char * audio_inventory_summary(const settings_model_t * m, bool capture);
void audio_foreground(settings_model_t * m, bool active);
const char * audio_trial_blocked(const settings_model_t * m);
void audio_inventory_refresh(settings_model_t * m);
bool audio_inventory_select(settings_model_t * m, int row);
bool audio_inventory_input(settings_model_t * m, settings_key_t key);
