#pragma once

#include "menus/audio/audio.h"

/* Rows in a device's settings. The main list uses device slots instead. */
enum { MIC_GAIN, MIC_AUTO_GAIN, MIC_ECHO_CANCELLATION, MIC_NOISE_REDUCTION };
enum { MIC_MUTE = MIC_SOURCE_COUNT };

enum { MIC_INPUT_SWITCH = MIC_MUTE + 1, MIC_INPUT_INFO };
int mic_filtered_count(const settings_model_t * m);
bool mic_same_input(const audio_pcm_t * a, const audio_pcm_t * b);
bool mic_adjust(settings_model_t * m, input_op_t op, unsigned value);
bool mic_card_allowed(const mic_filter_t * filter, const char * card, int device);
bool mic_input_available(const settings_model_t * m, int id);
bool mic_is_builtin(const settings_model_t * m, int id);
int mic_current_input(const settings_model_t * m);
const char * mic_input_name(const settings_model_t * m, int id);
bool mic_use_input(settings_model_t * m, int id);
bool mic_in_detail(const settings_model_t * m);
int mic_settings_device(const settings_model_t * m);
uint8_t mic_control_value(const settings_model_t * m, int id, setting_id_t key);
bool mic_set_gain(settings_model_t * m, unsigned value);
