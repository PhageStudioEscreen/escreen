#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPECTRUM_BANDS 60
#define PLAYBACK_RATE 48000
#define PLAYBACK_CHANNELS 2
#define WAVEFORM_MS 1000
#define WAVEFORM_FRAMES (PLAYBACK_RATE * WAVEFORM_MS / 1000)
#define WAVEFORM_COLUMNS 480
#define WAVEFORM_COLUMN_FRAMES (WAVEFORM_FRAMES / WAVEFORM_COLUMNS)
/* Extra history lets the display scroll between bursts of ALSA writes. */
#define WAVEFORM_HISTORY (WAVEFORM_COLUMNS + PLAYBACK_RATE / 10 / WAVEFORM_COLUMN_FRAMES)

typedef struct {
    int16_t low, high;
} waveform_column_t;

typedef struct {
    float bands[SPECTRUM_BANDS]; /* 0..1, -84..0 dBFS */
    waveform_column_t waveform[WAVEFORM_HISTORY];
    uint64_t waveform_count; /* completed columns; next index = count % history */
    int rms_db;
    bool playing;
} spectrum_snapshot_t;

/* Single producer: interleaved S16 stereo frames accepted by ALSA. */
void audio_spectrum_init(void);
void audio_spectrum_push(const int16_t * samples, size_t frames);
void audio_spectrum_close(void);

/* LVGL reads a consistent snapshot of both the frequency and time domains. */
void audio_spectrum_snapshot(spectrum_snapshot_t * snapshot);
float audio_spectrum_band_position(float hz);
