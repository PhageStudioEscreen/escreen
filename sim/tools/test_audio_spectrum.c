/* From the project root:
 * cc -Iapps/helloworld/src sim/tools/test_audio_spectrum.c \
 *    apps/helloworld/src/audio_spectrum.c -lavutil -lm -pthread -o /tmp/test_audio_spectrum
 * No sound card, microphone, display or sample file is needed. */
#include <assert.h>
#include <math.h>
#include <stdlib.h>

#include "audio_spectrum.h"

static void check_waveform(void)
{
    enum { total = (WAVEFORM_HISTORY + 85) * WAVEFORM_COLUMN_FRAMES + 13 };
    static int16_t samples[total * PLAYBACK_CHANNELS];
    spectrum_snapshot_t snapshot;
    assert(WAVEFORM_FRAMES == 48000 && WAVEFORM_COLUMN_FRAMES == 100);
    for(int i = 0; i < total; i++) {
        samples[2 * i]     = i - total / 2;
        samples[2 * i + 1] = 24000 - i / 2;
    }
    int spike          = total - 30;
    samples[2 * spike] = samples[2 * spike + 1] = INT16_MIN;
    samples[2 * spike + 2] = samples[2 * spike + 3] = INT16_MAX;
    audio_spectrum_init();
    /* Split across column boundaries and wrap the entire history ring. */
    for(int i = 0; i < total; i += 1152) audio_spectrum_push(samples + 2 * i, total - i < 1152 ? total - i : 1152);
    audio_spectrum_snapshot(&snapshot);
    assert(snapshot.waveform_count == total / WAVEFORM_COLUMN_FRAMES);
    for(int c = total / WAVEFORM_COLUMN_FRAMES - WAVEFORM_HISTORY; c < total / WAVEFORM_COLUMN_FRAMES; c++) {
        int lo = INT16_MAX, hi = INT16_MIN;
        for(int j = 0; j < WAVEFORM_COLUMN_FRAMES; j++) {
            int i    = c * WAVEFORM_COLUMN_FRAMES + j;
            int mono = (samples[2 * i] + samples[2 * i + 1]) / 2;
            if(mono < lo) lo = mono;
            if(mono > hi) hi = mono;
        }
        waveform_column_t col = snapshot.waveform[c % WAVEFORM_HISTORY];
        assert(col.low == lo && col.high == hi);
    }
    audio_spectrum_close();
}

static void check_tone(int left, int right, int rms_db, float peak_db)
{
    int16_t samples[4096 * PLAYBACK_CHANNELS];
    spectrum_snapshot_t snapshot;
    const float hz = 1500; /* exact FFT bin at 48 kHz */

    audio_spectrum_init();
    for(int i = 0; i < 4096; i++) {
        int16_t sample     = lround(16384 * sin(2 * M_PI * hz * i / PLAYBACK_RATE));
        samples[2 * i]     = left * sample;
        samples[2 * i + 1] = right * sample;
    }

    /* Short writes, then a write spanning two FFT windows. */
    audio_spectrum_push(samples, 23);
    audio_spectrum_push(samples + 2 * 23, 1024);
    audio_spectrum_snapshot(&snapshot);
    assert(!snapshot.playing);
    /* The trace starts before the first FFT and leaves old history blank. */
    assert(snapshot.waveform_count == 1047 / WAVEFORM_COLUMN_FRAMES);
    for(unsigned i = 0; i < WAVEFORM_HISTORY; i++) {
        if(i >= snapshot.waveform_count || left == -right)
            assert(!snapshot.waveform[i].low && !snapshot.waveform[i].high);
    }
    audio_spectrum_push(samples + 2 * 1047, 4096 - 1047);
    audio_spectrum_snapshot(&snapshot);
    assert(snapshot.playing && snapshot.rms_db == rms_db);

    int peak = 0;
    for(int i = 0; i < SPECTRUM_BANDS; i++) {
        assert(snapshot.bands[i] >= 0 && snapshot.bands[i] <= 1);
        if(snapshot.bands[i] > snapshot.bands[peak]) peak = i;
    }
    if(left || right) {
        int expected = (int)(audio_spectrum_band_position(hz) * SPECTRUM_BANDS);
        assert(abs(peak - expected) <= 1);
    }
    assert(fabsf(84 * (snapshot.bands[peak] - 1) - peak_db) < 0.1f);

    audio_spectrum_close();
    audio_spectrum_snapshot(&snapshot);
    assert(!snapshot.playing && snapshot.bands[peak] == 0);
    assert(!snapshot.waveform_count);
    for(int i = 0; i < WAVEFORM_HISTORY; i++) assert(!snapshot.waveform[i].low && !snapshot.waveform[i].high);
}

int main(void)
{
    check_waveform();
    check_tone(1, 0, -12, -9.03f);
    check_tone(0, 1, -12, -9.03f);
    check_tone(1, 1, -9, -6.02f);
    check_tone(1, -1, -9, -6.02f);
    check_tone(0, 0, -100, -84.0f);
    return 0;
}
