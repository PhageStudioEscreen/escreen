#include "bell.h"

#include <alsa/asoundlib.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { RATE = 48000, BLOCK = 240 };
static atomic_bool stop, failed;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool playing, pending;
static const tone_t * requested;

/* Two soft strikes of the same bell. Leave silence for the amplifier to settle. */
static float strike(float t)
{
    if(t < 0.0f) return 0.0f;
    float phase = t * 2.0f * 3.14159265f * 880.0f;
    float body  = sinf(phase) + 0.32f * sinf(phase * 2.014f) + 0.13f * sinf(phase * 3.85f);
    return body * fminf(t * 140.0f, 1.0f) * expf(-6.0f * t);
}

static int ring(snd_pcm_t * pcm, const tone_t * tone, FILE * fp)
{
    unsigned rate   = fp ? tone->rate : RATE;
    unsigned frames = fp ? tone->frames : RATE * 2;
    int err         = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1, 60000);
    if(err < 0) return err;

    int16_t samples[BLOCK * 2];
    for(unsigned base = 0; base < frames && !stop; base += BLOCK) {
        int size = frames - base < BLOCK ? frames - base : BLOCK;
        if(fp) {
            if(fread(samples, 2 * tone->channels, size, fp) != (size_t)size) return -EIO;
            if(tone->channels == 1) {
                for(int i = size - 1; i >= 0; i--) samples[2 * i + 1] = samples[2 * i] = samples[i];
            }
        } else {
            /* Missing all resources must not silence the timer. */
            for(int i = 0; i < size; i++) {
                float t        = (float)(base + i) / RATE;
                float value    = strike(t - 0.08f) + strike(t - 0.62f);
                samples[2 * i] = samples[2 * i + 1] = (int16_t)(value * 12000);
            }
        }
        for(int pos = 0; pos < size && !stop;) {
            snd_pcm_sframes_t n = snd_pcm_writei(pcm, samples + 2 * pos, size - pos);
            if(n < 0) {
                err = snd_pcm_recover(pcm, (int)n, 1);
                if(err < 0) return err;
            } else if(n == 0)
                return -EIO;
            else
                pos += (int)n;
        }
    }
    return stop ? snd_pcm_drop(pcm) : snd_pcm_drain(pcm);
}

static int play(const tone_t * tone)
{
    FILE * fp           = tone ? tone_open(tone) : NULL;
    const char * device = getenv("PGS_SND_CARD");
    if(!device || !*device) {
        device = "default";
#if defined(PC_SIM) && PC_SIM
        const char * driver = getenv("SDL_AUDIODRIVER");
        if(driver && !strcmp(driver, "dummy")) device = "null";
#endif
    }
    snd_pcm_t * pcm;
    int err = snd_pcm_open(&pcm, device, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
    if(err >= 0) {
        err = snd_pcm_nonblock(pcm, 0);
        if(!err) err = ring(pcm, tone, fp);
        snd_pcm_close(pcm);
    }
    if(fp)
        fclose(fp);
    else if(tone && !err)
        return -ENOENT;
    return err;
}

/* Keep just the latest request. Switching rapidly must never overlap two
 * streams, drop a real alarm behind a preview, or block the LVGL thread. */
static void * worker(void * unused)
{
    (void)unused;
    pthread_mutex_lock(&lock);
    while(pending) {
        const tone_t * tone = requested;
        pending             = false;
        stop                = false;
        pthread_mutex_unlock(&lock);
        int err = play(tone);
        pthread_mutex_lock(&lock);
        if(err < 0 && !stop) {
            fprintf(stderr, "Pomodoro bell: %s\n", snd_strerror(err));
            failed = true;
        }
    }
    playing = false;
    pthread_mutex_unlock(&lock);
    return NULL;
}

void bell_play(const tone_t * tone)
{
    pthread_mutex_lock(&lock);
    stop      = true;
    failed    = false;
    requested = tone;
    pending   = true;
    if(!playing) {
        pthread_t thread;
        if(pthread_create(&thread, NULL, worker, NULL)) {
            pending = false;
            failed  = true;
        } else {
            playing = true;
            pthread_detach(thread);
        }
    }
    pthread_mutex_unlock(&lock);
}

void bell_stop(void)
{
    pthread_mutex_lock(&lock);
    pending = false;
    stop    = true;
    failed  = false;
    pthread_mutex_unlock(&lock);
}

bool bell_failed(void)
{
    return atomic_exchange(&failed, false);
}
