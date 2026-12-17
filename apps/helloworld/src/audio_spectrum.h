#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPECTRUM_BANDS 60
#define PLAYBACK_RATE 48000
#define PLAYBACK_CHANNELS 2

typedef struct {
    float bands[SPECTRUM_BANDS]; /* 0..1, -84..0 dBFS */
    int rms_db;
    bool playing;
} spectrum_snapshot_t;

/* Single producer: interleaved S16 stereo frames accepted by ALSA. */
void audio_spectrum_init(void);
void audio_spectrum_push(const int16_t * samples, size_t frames);
void audio_spectrum_close(void);

void audio_spectrum_snapshot(spectrum_snapshot_t * snapshot);
float audio_spectrum_band_position(float hz);
