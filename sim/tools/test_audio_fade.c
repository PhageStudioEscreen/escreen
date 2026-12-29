/* From the project root:
 * S=apps/helloworld/src
 * cc -I"$S" sim/tools/test_audio_fade.c "$S/audio_player.c" "$S/audio_spectrum.c" \
 *    -Wl,--wrap=swr_convert,--wrap=snd_pcm_writei,--wrap=snd_pcm_drain \
 *    -lavformat -lavcodec -lavutil -lswresample -lasound -lm -pthread -o /tmp/test_audio_fade
 * /tmp/test_audio_fade apps/helloworld/resources/music.mp3
 */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <alsa/asoundlib.h>
#include <libswresample/swresample.h>

#include "audio_player.h"
#include "audio_spectrum.h"

enum { FADE = PLAYBACK_RATE * 300 / 1000, TAIL = PLAYBACK_RATE * 20 / 1000 };
static pthread_barrier_t ready;
static int blocks, position, drained;

/* Use the player's decoder loop but feed a known bipolar signal, so even
 * a one-frame jump or applying the gain twice on a short write is visible. */
int __wrap_swr_convert(SwrContext * s, uint8_t ** out, int capacity, const uint8_t ** in, int count)
{
    (void)s;
    (void)in;
    (void)count;
    assert(capacity >= 1152);
    int16_t * samples = (int16_t *)out[0];
    for(int i = 0; i < 1152; i++) {
        samples[2 * i]     = 30000;
        samples[2 * i + 1] = -16000;
    }
    blocks++;
    return 1152;
}

snd_pcm_sframes_t __wrap_snd_pcm_writei(snd_pcm_t * pcm, const void * data, snd_pcm_uframes_t frames)
{
    (void)pcm;
    assert(!drained);
    if(blocks == 4 && frames == 1152) audio_player_fade_out(100);
    const int16_t * samples = data;
    int n                   = frames > 73 ? 73 : (int)frames;
    for(int i = 0; i < n; i++) {
        if(blocks == 1) {
            assert(samples[2 * i] == 30000 && samples[2 * i + 1] == -16000);
            continue;
        }
        double t = position < FADE ? 1.0 - (double)position / (FADE - 1) : 0;
        assert(abs(samples[2 * i] - (int)(30000 * t * t)) <= 1);
        assert(abs(samples[2 * i + 1] - (int)(-16000 * t * t)) <= 1);
        if(position >= FADE - 1) assert(!samples[2 * i] && !samples[2 * i + 1]);
        position++;
    }
    if(blocks == 1 && frames == 1152) {
        pthread_barrier_wait(&ready);
        pthread_barrier_wait(&ready);
    }
    return n;
}

int __wrap_snd_pcm_drain(snd_pcm_t * pcm)
{
    (void)pcm;
    assert(position == FADE + TAIL);
    drained++;
    return 0;
}

int main(int argc, char ** argv)
{
    assert(argc == 2);
    alarm(10);
    setenv("PGS_SND_CARD", "null", 1);
    pthread_barrier_init(&ready, NULL, 2);
    for(int list = 0; list <= 1; list++) {
        blocks = position = drained = 0;
        char paths[1024];
        snprintf(paths, sizeof(paths), "%s:%s", argv[1], argv[1]);
        int rc = list ? audio_player_start_list(paths) : audio_player_start(argv[1]);
        assert(rc == 0);
        pthread_barrier_wait(&ready);
        audio_player_fade_out(300);
        pthread_barrier_wait(&ready);
        assert(audio_player_stop() == 0);
        assert(!audio_player_is_running() && drained == 1);
    }
    pthread_barrier_destroy(&ready);
    return 0;
}
