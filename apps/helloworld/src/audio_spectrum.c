#include "audio_spectrum.h"

#include <libavutil/mem.h>
#include <libavutil/tx.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#define FFT_SIZE 2048

/* Only the snapshot is shared between the player and LVGL. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static spectrum_snapshot_t latest;
static AVTXContext * ctx;
static av_tx_fn transform;
static AVComplexFloat * in;
static AVComplexFloat * out;
static float window[FFT_SIZE];
static unsigned edge[SPECTRUM_BANDS + 1];
static int16_t pcm[FFT_SIZE * PLAYBACK_CHANNELS];
static size_t filled;
static waveform_column_t partial;
static unsigned partial_frames;

_Static_assert(WAVEFORM_FRAMES % WAVEFORM_COLUMNS == 0, "Use whole PCM frames per column");

void audio_spectrum_snapshot(spectrum_snapshot_t * snapshot)
{
    pthread_mutex_lock(&lock);
    *snapshot = latest;
    pthread_mutex_unlock(&lock);
}

float audio_spectrum_band_position(float hz)
{
    return log1pf(hz / 300.0f) / log1pf((PLAYBACK_RATE / 2) / 300.0f);
}

void audio_spectrum_close(void)
{
    av_tx_uninit(&ctx);
    av_freep(&in);
    av_freep(&out);
    filled         = 0;
    partial_frames = 0;
    pthread_mutex_lock(&lock);
    latest = (spectrum_snapshot_t){0};
    pthread_mutex_unlock(&lock);
}

void audio_spectrum_init(void)
{
    in  = av_malloc_array(FFT_SIZE, sizeof(*in));
    out = av_malloc_array(FFT_SIZE, sizeof(*out));
    if(!in || !out || av_tx_init(&ctx, &transform, AV_TX_FLOAT_FFT, 0, FFT_SIZE, NULL, 0) < 0) {
        fprintf(stderr, "Playback FFT initialization failed\n");
        audio_spectrum_close();
        return;
    }

    for(int i = 0; i < FFT_SIZE; i++) window[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / FFT_SIZE);

    /* Omit DC. Use the same frequency scale as the axis labels. */
    unsigned band = 0;
    edge[0]       = 1;
    for(unsigned bin = 1; bin <= FFT_SIZE / 2; bin++) {
        float hz = (bin - 0.5f) * PLAYBACK_RATE / FFT_SIZE;
        while(band + 1 < SPECTRUM_BANDS && audio_spectrum_band_position(hz) * SPECTRUM_BANDS >= band + 1)
            edge[++band] = bin;
    }
    edge[SPECTRUM_BANDS] = FFT_SIZE / 2 + 1;
}

static float power(AVComplexFloat z)
{
    return z.re * z.re + z.im * z.im;
}

static void analyze(void)
{
    int32_t sum_l = 0, sum_r = 0;
    for(int i = 0; i < FFT_SIZE; i++) {
        sum_l += pcm[2 * i];
        sum_r += pcm[2 * i + 1];
    }
    float mean_l = (float)sum_l / FFT_SIZE;
    float mean_r = (float)sum_r / FFT_SIZE;
    float energy = 0;
    for(int i = 0; i < FFT_SIZE; i++) {
        float l = (pcm[2 * i] - mean_l) / 32768.0f;
        float r = (pcm[2 * i + 1] - mean_r) / 32768.0f;
        energy += l * l + r * r;
        in[i] = (AVComplexFloat){l * window[i], r * window[i]};
    }
    transform(ctx, out, in, sizeof(*in));

    int rms_db = lroundf(10.0f * log10f(fmaxf(energy / (2 * FFT_SIZE), 1e-10f)));
    float levels[SPECTRUM_BANDS];
    for(int b = 0; b < SPECTRUM_BANDS; b++) {
        float peak = 0;
        for(unsigned k = edge[b]; k < edge[b + 1]; k++) {
            /* FFT(L + iR): combine conjugate bins to average channel power
             * without cancelling out-of-phase stereo. Correct Hann gain. */
            float p = (power(out[k]) + power(out[FFT_SIZE - k])) / (FFT_SIZE * FFT_SIZE);
            if(k != FFT_SIZE / 2) p *= 4.0f;
            peak = fmaxf(peak, p);
        }
        float db  = 10.0f * log10f(fmaxf(peak, 1e-10f));
        levels[b] = fminf(1.0f, fmaxf(0.0f, 1.0f + db / 84.0f));
    }

    pthread_mutex_lock(&lock);
    latest.playing = true;
    latest.rms_db  = rms_db;
    /* Publish raw levels: the waterfall needs real transients, while the
     * bar views apply their own visual decay. */
    memcpy(latest.bands, levels, sizeof(levels));
    pthread_mutex_unlock(&lock);
}

void audio_spectrum_push(const int16_t * samples, size_t frames)
{
    if(!ctx || !frames) return;

    /* Anchor each column to the audio stream, not to the UI refresh or an
     * ALSA write. Carry an unfinished column across short writes. */
    pthread_mutex_lock(&lock);
    for(size_t i = 0; i < frames; i++) {
        int16_t mono = ((int32_t)samples[2 * i] + samples[2 * i + 1]) / 2;
        if(!partial_frames || mono < partial.low) partial.low = mono;
        if(!partial_frames || mono > partial.high) partial.high = mono;
        if(++partial_frames == WAVEFORM_COLUMN_FRAMES) {
            latest.waveform[latest.waveform_count % WAVEFORM_HISTORY] = partial;
            latest.waveform_count++;
            partial_frames = 0;
        }
    }
    pthread_mutex_unlock(&lock);

    while(frames) {
        size_t n = FFT_SIZE - filled;
        if(n > frames) n = frames;
        memcpy(pcm + filled * PLAYBACK_CHANNELS, samples, n * PLAYBACK_CHANNELS * sizeof(*samples));
        samples += n * PLAYBACK_CHANNELS;
        frames -= n;
        filled += n;
        if(filled == FFT_SIZE) {
            analyze();
            filled = 0;
        }
    }
}
