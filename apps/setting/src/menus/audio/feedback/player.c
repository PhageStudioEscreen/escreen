#include "menus/audio/feedback/feedback.h"
#include "settings_model.h"
#include "menus/audio/feedback/stream.h"

#include <pthread.h>
#include <time.h>
#include <string.h>
#include <unistd.h>

#if defined(PC_SIM) && PC_SIM
#include <SDL2/SDL.h>
#else
#include "backend/device/playback.h"
#include <alsa/asoundlib.h>
#endif

/* A single interruptible slot: no queue of old clicks behind a slow PCM. */
static struct
{
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    bool started, quit, cancel, failed, trial_ok;
    audio_pcm_t target;
    unsigned session;
    feedback_event_t event;
    uint32_t submitted;
    unsigned volume;
} player = {.lock = PTHREAD_MUTEX_INITIALIZER, .changed = PTHREAD_COND_INITIALIZER};

static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

static bool cancelled(void)
{
    pthread_mutex_lock(&player.lock);
    bool stop = player.quit || player.cancel;
    pthread_mutex_unlock(&player.lock);
    return stop || !feedback_in_foreground();
}

#if defined(PC_SIM) && PC_SIM
static SDL_AudioDeviceID device;
static bool initialized;

static bool play(feedback_event_t event, unsigned volume, uint32_t start, int16_t * samples)
{
    if(!initialized) initialized = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    if(!initialized) return false;
    if(!device) {
        SDL_AudioSpec spec = {.freq = FEEDBACK_RATE, .format = AUDIO_S16SYS, .channels = 2, .samples = 512};
        device             = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
        if(!device) return false;
    }
    unsigned frames = feedback_samples(event, volume, samples);
    if(cancelled() || now_ms() - start > 180) return event != FEEDBACK_TEST;
    if(SDL_QueueAudio(device, samples, frames * 2 * sizeof(*samples))) return false;
    SDL_PauseAudioDevice(device, 0);
    while(SDL_GetQueuedAudioSize(device)) {
        if(cancelled() || now_ms() - start > frames * 1000u / FEEDBACK_RATE + 350) {
            SDL_PauseAudioDevice(device, 1);
            SDL_ClearQueuedAudio(device);
            return cancelled();
        }
        usleep(4000);
    }
    SDL_PauseAudioDevice(device, 1);
    return true;
}
#else
static long pcm_write(void * pcm, const int16_t * data, unsigned frames)
{
    return snd_pcm_writei(pcm, data, frames);
}

static int pcm_prepare(void * pcm)
{
    return snd_pcm_prepare(pcm);
}

static int pcm_drain(void * pcm)
{
    return snd_pcm_drain(pcm);
}

static void pcm_wait(void * pcm)
{
    (void)pcm;
    usleep(4000);
}

static bool play(feedback_event_t event, unsigned volume, uint32_t start, int16_t * samples)
{
    /* Do not substitute another endpoint, open capture or change a mixer
     * for feedback. Confirm both the board profile and the latest gate. */
    static audio_inventory_t list;
    audio_read_inventory(&list, "");
    if(event == FEEDBACK_TEST) {
        bool found = false;
        for(int i = 0; i < list.count; i++) {
            const audio_pcm_t * p = &list.items[i];
            if(!p->capture && p->instance == player.target.instance && p->node_time == player.target.node_time &&
               p->device == player.target.device && p->index == player.target.index &&
               !strcmp(p->card, player.target.card))
                found = true;
        }
        if(!found || list.partial) return false;
    }
    int generation = 0;
    if(device_playback(&list, (playback_target_t){volume, false}, false, &generation, 0) != PLAYBACK_MATCH)
        return false;
    if(cancelled() || now_ms() - start > 150) return event != FEEDBACK_TEST;
    snd_pcm_t * pcm = NULL;
    if(snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK) < 0) return false;
    bool ok = false;
    if(snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, FEEDBACK_RATE, 1, 64000) < 0)
        goto done;
    unsigned frames          = feedback_samples(event, 100, samples);
    feedback_stream_t stream = {pcm, pcm_write, pcm_prepare, pcm_drain, pcm_wait, cancelled, now_ms};
    ok                       = feedback_stream(&stream, samples, frames, start);
done:
    if(!ok) snd_pcm_drop(pcm);
    snd_pcm_close(pcm);
    return ok;
}
#endif

static void * run(void * unused)
{
    (void)unused;
    static int16_t samples[2 * FEEDBACK_MAX_FRAMES];
    pthread_mutex_lock(&player.lock);
    while(!player.quit) {
        while(!player.quit && !player.event) pthread_cond_wait(&player.changed, &player.lock);
        if(player.quit) break;
        feedback_event_t event = player.event;
        unsigned volume        = player.volume;
        uint32_t start         = player.submitted;
        pthread_mutex_unlock(&player.lock);
        bool ok = cancelled() || play(event, volume, start, samples);
        pthread_mutex_lock(&player.lock);
        if(event == FEEDBACK_TEST)
            player.trial_ok = ok && !player.cancel;
        else if(!player.cancel)
            player.failed = !ok;
        player.event = FEEDBACK_NONE;
    }
    pthread_mutex_unlock(&player.lock);
#if defined(PC_SIM) && PC_SIM
    if(device) SDL_CloseAudioDevice(device);
    if(initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
#endif
    return NULL;
}

void feedback_update(settings_model_t * model, uint32_t now)
{
    static feedback_state_t state;
    settings_data_t * data = &model->data;
    bool active =
        feedback_in_foreground() && !data->audio_suspended && (!model->backend->stage || data->preferences.available);
    settings_audio_t * sound = &model->sound;
    if(!active || (sound->trial != TRIAL_IDLE && audio_trial_blocked(model))) sound->trial = TRIAL_IDLE;
    feedback_event_t event = feedback_take(&state, model, active, now);
    pthread_mutex_lock(&player.lock);
    if(player.event && (!active || player.session != data->audio_session || !feedback_allowed(data, player.event) ||
                        player.volume != data->values[KEY_SOUND_VOLUME].number ||
                        (player.event == FEEDBACK_VOLUME && (model->page != PAGE_SOUND || sound->picking)) ||
                        (player.event == FEEDBACK_TEST && sound->trial != TRIAL_PLAYING)))
        player.cancel = true;
    if(event == FEEDBACK_VOLUME && player.event) {
        /* Let the previous PCM close before starting the latest level.
         * Keep the original deadline and never queue a series of clicks. */
        player.cancel = true;
        state.pending = FEEDBACK_VOLUME;
    }
    if(sound->trial == TRIAL_PLAYING && !player.event) sound->trial = player.trial_ok ? TRIAL_DONE : TRIAL_FAILED;
    if(sound->trial == TRIAL_REQUESTED) {
        /* A deliberate test takes priority over a short navigation click. */
        if(player.event) player.cancel = true;
        event         = FEEDBACK_TEST;
        state.pending = FEEDBACK_NONE;
    }
    if(event && !player.event && !player.quit) {
        if(!player.started) player.started = !pthread_create(&player.thread, NULL, run, NULL);
        if(player.started) {
            player.submitted = now_ms();
            player.event     = event;
            player.session   = data->audio_session;
            player.volume    = data->values[KEY_SOUND_VOLUME].number;
            player.cancel    = false;
            if(event == FEEDBACK_TEST) {
                player.target = sound->pcm;
                sound->trial  = TRIAL_PLAYING;
            }
            pthread_cond_signal(&player.changed);
        } else if(event == FEEDBACK_TEST)
            sound->trial = TRIAL_FAILED;
        else
            player.failed = true;
    }
    data->feedback_failed = player.failed;
    pthread_mutex_unlock(&player.lock);
}

void feedback_close(void)
{
    pthread_mutex_lock(&player.lock);
    player.quit = true;
    pthread_cond_signal(&player.changed);
    pthread_mutex_unlock(&player.lock);
    if(player.started) pthread_join(player.thread, NULL);
}
