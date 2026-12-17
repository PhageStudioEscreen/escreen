/* From the project root:
 * cc -Iapps/helloworld/src sim/tools/test_audio_spectrum.c \
 *    apps/helloworld/src/audio_spectrum.c -lavutil -lm -pthread -o /tmp/test_audio_spectrum
 * No sound card, microphone, display or sample file is needed. */
#include <assert.h>
#include <math.h>
#include <stdlib.h>

#include "audio_spectrum.h"

static void check_tone(int left, int right, int rms_db, float peak_db)
{
    int16_t samples[4096 * PLAYBACK_CHANNELS];
    spectrum_snapshot_t snapshot;
    const float hz = 1500; /* exact FFT bin at 48 kHz */

    audio_spectrum_init();
    for(int i = 0; i < 4096; i++) {
        int16_t sample = lround(16384 * sin(2 * M_PI * hz * i / PLAYBACK_RATE));
        samples[2 * i] = left * sample;
        samples[2 * i + 1] = right * sample;
    }

    /* Short writes, then a write spanning two FFT windows. */
    audio_spectrum_push(samples, 23);
    audio_spectrum_push(samples + 2 * 23, 1024);
    audio_spectrum_snapshot(&snapshot);
    assert(!snapshot.playing);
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
}

int main(void)
{
    check_tone(1, 0, -12, -9.03f);
    check_tone(0, 1, -12, -9.03f);
    check_tone(1, 1, -9, -6.02f);
    check_tone(1, -1, -9, -6.02f);
    check_tone(0, 0, -100, -84.0f);
    return 0;
}
