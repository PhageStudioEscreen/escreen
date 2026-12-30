#include "alert.h"
#include "preferences.h"

#include <alsa/asoundlib.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static atomic_int requested;
static atomic_bool playing, failed, stop;

bool alert_enabled(void)
{
    return prefs_get()->sound;
}

bool alert_toggle(void)
{
    quota_prefs_t change = *prefs_get();
    change.sound         = !change.sound;
    if(!prefs_save(&change)) return false;
    if(!change.sound) {
        requested = 0;
        stop      = true;
    }
    return true;
}

bool alert_failed(void)
{
    return atomic_exchange(&failed, false);
}

/* A one-second pulse per severity step, with a soft attack and release. Never change mixer volume. */
static bool pulses(snd_pcm_t * pcm, int level)
{
    enum { rate = 48000, lead = rate / 20, cycle = rate * 6 / 5 };
    float hz  = level == ALERT_RECOVERY ? 660.0f : 880.0f;
    int count = level == ALERT_RECOVERY ? 1 : level >= 4 ? 3 : level >= 3 ? 2 : 1;
    int16_t samples[480];
    for(int base = 0; base < lead + count * cycle && !stop; base += 240) {
        for(int i = 0; i < 240; i++) {
            int pos        = base + i - lead;
            float t        = (pos % cycle) / (float)rate;
            float gain     = pos < 0 || t >= 1.0f ? 0 : fminf(1, t * 80) * expf(-2.4f * t) * fminf(1, (1 - t) * 12);
            samples[2 * i] = samples[2 * i + 1] = (int16_t)(10500 * gain * sinf(2 * 3.14159265f * hz * t));
        }
        for(int offset = 0; offset < 240 && !stop;) {
            int n = snd_pcm_writei(pcm, samples + 2 * offset, 240 - offset);
            if(n < 0) {
                if(snd_pcm_recover(pcm, n, 1) < 0) return false;
            } else if(n == 0)
                return false;
            else
                offset += n;
        }
    }
    return (stop ? snd_pcm_drop(pcm) : snd_pcm_drain(pcm)) >= 0;
}

static void * play(void * ignored)
{
    (void)ignored;
    const char * card = getenv("PGS_SND_CARD");
    if(!card || !*card) card = "default";
    while(true) {
        int level = atomic_exchange(&requested, 0);
        if(level) {
            snd_pcm_t * pcm = NULL;
            bool ok         = snd_pcm_open(&pcm, card, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) >= 0;
            if(ok) {
                ok = snd_pcm_nonblock(pcm, 0) >= 0 &&
                     snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 1,
                                        60000) >= 0 &&
                     pulses(pcm, level);
                snd_pcm_close(pcm);
            }
            if(!ok && !stop) failed = true;
        }
        playing = false;
        if(!requested || atomic_exchange(&playing, true)) break;
    }
    return NULL;
}

void alert_play(int level)
{
    if(!alert_enabled() || level <= 0 || prefs_quiet(prefs_get(), time(NULL))) return;
    stop      = false;
    requested = level;
    if(atomic_exchange(&playing, true)) return;
    pthread_t thread;
    if(pthread_create(&thread, NULL, play, NULL)) {
        playing = false;
        failed  = true;
    } else
        pthread_detach(thread);
}
