#include "menus/audio/feedback/feedback.h"
#include "settings_model.h"

#include "menus/audio/feedback/stream.h"
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>

static settings_model_t model;
static feedback_state_t feedback;

static feedback_event_t take(uint32_t now)
{
    return feedback_take(&feedback, &model, true, now);
}

/* Measure each attack rather than counting harmonics of one long note.
 * Each 100 ms window must be dominated by a different pitch. */
static void check_chime(const int16_t * stereo)
{
    static const double hz[]   = {440.0, 659.25, 830.61, 554.37};
    static const unsigned ms[] = {40, 300, 630, 1010};
    for(unsigned i = 0; i < 4; i++) {
        unsigned begin = ms[i] * (FEEDBACK_RATE / 1000);
        double energy = 0, re = 0, im = 0;
        for(unsigned j = 0; j < FEEDBACK_RATE / 10; j++) {
            double y     = stereo[2 * (begin + j)];
            double phase = 6.28318530718 * hz[i] * j / FEEDBACK_RATE;
            energy += y * y;
            re += y * cos(phase);
            im += y * sin(phase);
        }
        assert(energy > 0 && 2 * (re * re + im * im) > 0.6 * energy * (FEEDBACK_RATE / 10));
    }
}

static void waveform(feedback_event_t event)
{
    static int16_t stereo[2 * FEEDBACK_MAX_FRAMES];
    unsigned frames = feedback_samples(event, 100, stereo);
    assert(frames && frames <= FEEDBACK_MAX_FRAMES && !stereo[0] && !stereo[2 * frames - 1]);
    int peak = 0;
    long sum = 0;
    for(unsigned i = 0; i < frames; i++) {
        assert(stereo[2 * i] == stereo[2 * i + 1]);
        int level = abs(stereo[2 * i]);
        if(level > peak) peak = level;
        sum += stereo[2 * i];
    }
    assert(labs(sum) < (long)frames * 3);
    if(event == FEEDBACK_TEST || event == FEEDBACK_VOLUME) {
        check_chime(stereo);
        assert(frames == 2 * FEEDBACK_RATE && peak > 8850 && peak < 9000);
        /* Distinguish audible duration from a short transient padded with silence. */
        for(unsigned block = 0; block < 20; block++) {
            unsigned energy = 0;
            for(unsigned i = block * 4800; i < (block + 1) * 4800; i++) energy += abs(stereo[2 * i]);
            assert(energy / 4800 > (block == 19 ? 65 : 450));
        }
        assert(feedback_samples(event, 50, stereo) == frames);
        int half = 0;
        for(unsigned i = 0; i < frames; i++)
            if(abs(stereo[2 * i]) > half) half = abs(stereo[2 * i]);
        assert(fabs(20 * log10((double)half / peak) + 9.5) < 0.03);
    } else {
        assert(frames == (event == FEEDBACK_KEY ? 1152u : 3840u));
        assert(peak > 1000 && peak <= 2100);
    }
    assert(!feedback_samples(event, 0, stereo));
}

typedef struct
{
    int16_t samples[32];
    unsigned calls, offset, recovered, drains;
    bool stalled, repeat_underrun, interrupted;
    uint32_t clock;
} fake_stream_t;
static fake_stream_t stream;

static long write_frames(void * arg, const int16_t * data, unsigned count)
{
    fake_stream_t * f = arg;
    assert(data == f->samples + 2 * f->offset && count == 16 - f->offset);
    if(f->stalled) return -EAGAIN;
    if(f->repeat_underrun || f->calls++ == 1) return -EPIPE;
    unsigned n = count < 5 ? count : 5;
    f->offset += n;
    return n;
}

static int prepare(void * arg)
{
    ((fake_stream_t *)arg)->recovered++;
    return 0;
}

static int drain(void * arg)
{
    return ((fake_stream_t *)arg)->drains++ ? 0 : -EAGAIN;
}

static void wait_pcm(void * arg)
{
    ((fake_stream_t *)arg)->clock += 5;
}

static uint32_t clock_ms(void)
{
    return stream.clock;
}
static bool cancelled(void)
{
    return stream.interrupted;
}

static void check_stream(void)
{
    const feedback_stream_t ops = {&stream, write_frames, prepare, drain, wait_pcm, cancelled, clock_ms};
    assert(feedback_stream(&ops, stream.samples, 16, 0));
    assert(stream.offset == 16 && stream.recovered == 1 && stream.drains == 2);
    stream = (fake_stream_t){.repeat_underrun = true};
    assert(!feedback_stream(&ops, stream.samples, 16, 0) && stream.recovered == 1 && !stream.drains);
    stream = (fake_stream_t){.interrupted = true};
    assert(!feedback_stream(&ops, stream.samples, 16, 0) && !stream.calls && !stream.drains);
    stream = (fake_stream_t){.stalled = true, .clock = UINT32_MAX - 99};
    assert(!feedback_stream(&ops, stream.samples, 16, stream.clock) && stream.clock == 100);
}

static void check_trial(void)
{
    settings_init(&model);
    settings_data_t * d = &model.data;
    d->audio            = (audio_inventory_t){
                   .status = AUDIO_READY, .count = 1, .items = {{.card = "rockchipes8311", .instance = 21, .node_time = 33}}};
    d->playback                      = PLAYBACK_MATCH;
    d->values[KEY_SOUND_KEYS].number = d->values[KEY_SOUND_SYSTEM].number = 0;
    assert(settings_input(&model, NAV_DOWN) && settings_input(&model, NAV_ENTER));
    assert(settings_select(&model, SOUND_OUTPUT) && settings_input(&model, NAV_ENTER));
    assert(settings_input(&model, NAV_ENTER) && model.sound.pcm_detail);
    assert(!audio_trial_blocked(&model) && feedback_allowed(d, FEEDBACK_TEST));
    assert(settings_input(&model, NAV_ENTER) && model.sound.trial == TRIAL_REQUESTED);
    assert(settings_input(&model, NAV_ENTER) && model.sound.trial == TRIAL_IDLE);
    d->values[KEY_SOUND_MUTE].number = 1;
    assert(settings_input(&model, NAV_ENTER) && model.sound.trial == TRIAL_IDLE);
    d->values[KEY_SOUND_MUTE].number   = 0;
    d->values[KEY_SOUND_VOLUME].number = 0;
    assert(audio_trial_blocked(&model));
    d->values[KEY_SOUND_VOLUME].number = 45;
    d->playback                        = PLAYBACK_DIFFERENT;
    assert(audio_trial_blocked(&model));
    d->playback       = PLAYBACK_MATCH;
    model.sound.trial = TRIAL_PLAYING;
    d->audio.items[0].instance++;
    audio_inventory_refresh(&model);
    assert(model.sound.trial == TRIAL_IDLE);
    model.sound.trial       = TRIAL_PLAYING;
    d->feedback             = FEEDBACK_SAVED;
    d->input_command.op     = INPUT_SET_GAIN;
    d->request_playback     = true;
    d->preferences.dragging = true;
    audio_foreground(&model, false);
    settings_tick(&model, 20);
    assert(d->audio_suspended && !d->audio_watched && !d->input_watched && !d->input_command.op);
    assert(!settings_select(&model, 0) && !sound_set_volume(&model, 85));
    assert(!d->feedback && !d->preferences.dragging && !d->request_playback && !model.sound.trial);
    assert(settings_input(&model, NAV_ENTER) && !model.sound.trial);
    audio_foreground(&model, true);
    assert(!d->audio_suspended && d->request_audio && !model.sound.trial);
    model.sound.trial = TRIAL_PLAYING;
    assert(settings_input(&model, NAV_BACK) && !model.sound.trial && !model.sound.pcm_detail);
}

static bool unexpected_write(settings_data_t * data, setting_id_t key, uint8_t value)
{
    (void)data;
    (void)key;
    (void)value;
    assert(false);
    return false;
}

static void check_volume_preview(void)
{
    settings_init(&model);
    settings_data_t * d                = &model.data;
    d->audio.status                    = AUDIO_READY;
    d->playback                        = PLAYBACK_MATCH;
    d->values[KEY_SOUND_VOLUME].number = 45;
    d->values[KEY_SOUND_KEYS].number = d->values[KEY_SOUND_SYSTEM].number = 0;
    assert(settings_input(&model, NAV_DOWN) && settings_input(&model, NAV_ENTER));
    assert(!take(10));
    for(unsigned i = 0; i < 4; i++) {
        assert(settings_input(&model, NAV_RIGHT));
        assert(!take(100 + 90 * i));
    }
    assert(!take(529) && take(530) == FEEDBACK_VOLUME && !take(540));
    assert(settings_number(&model, KEY_SOUND_VOLUME) == 65);
    /* Clicking the thumb is an explicit audition, not another save. */
    model.sound.preview = VOLUME_RELEASE;
    assert(take(600) == FEEDBACK_VOLUME);
    assert(sound_set_volume(&model, 80));
    model.sound.preview = VOLUME_RELEASE;
    d->preferences.busy = true;
    assert(!take(650));
    feedback_saved(d, KEY_SOUND_VOLUME, 80);
    d->preferences.busy = false;
    d->playback_busy    = true;
    assert(!take(750));
    d->playback_busy = false;
    assert(take(780) == FEEDBACK_VOLUME && !take(820));
    d->values[KEY_SOUND_SYSTEM].number = 1;
    feedback_saved(d, KEY_SOUND_VOLUME, 80);
    assert(!take(950));
    assert(sound_set_volume(&model, 85) && !take(1000));
    d->preferences.failed = true;
    assert(!take(1180));
    d->preferences.failed = false;
    assert(!take(1300));
    assert(sound_set_volume(&model, 90) && !take(1400));
    d->playback = PLAYBACK_DIFFERENT;
    assert(!take(1600));
    d->playback = PLAYBACK_MATCH;
    assert(!take(1700));
    assert(sound_set_volume(&model, 95) && !take(1800));
    assert(settings_input(&model, NAV_BACK) && !take(1850));
    assert(settings_input(&model, NAV_ENTER) && !take(2100));
    assert(sound_set_volume(&model, 100) && !take(2200));
    assert(take(2400) == FEEDBACK_VOLUME);
    settings_backend_t guarded = *model.backend;
    guarded.write              = unexpected_write;
    model.backend              = &guarded;
    assert(settings_input(&model, NAV_RIGHT) && !take(2600));
    assert(take(2760) == FEEDBACK_VOLUME && !take(2800));
    assert(settings_input(&model, NAV_RIGHT) && !take(2810));
    assert(settings_input(&model, NAV_RIGHT) && !take(2900));
    assert(!take(3000) && take(3060) == FEEDBACK_VOLUME && !take(3070));
    assert(settings_number(&model, KEY_SOUND_VOLUME) == 100);
    d->values[KEY_SOUND_MUTE].number = 1;
    assert(settings_input(&model, NAV_RIGHT) && !take(3100) && !take(3300));
    d->values[KEY_SOUND_MUTE].number   = 0;
    d->values[KEY_SOUND_VOLUME].number = 0;
    assert(settings_input(&model, NAV_LEFT) && !take(3350) && !take(3550));
    d->values[KEY_SOUND_VOLUME].number = 100;
    model.backend                      = &settings_default_backend;
    model.sound.preview                = VOLUME_RELEASE;
    d->preferences.busy                = true;
    assert(!take(3600));
    d->preferences.busy = false;
    assert(!take(4600));
    assert(sound_set_volume(&model, 60) && !take(4800));
    d->audio_session++;
    assert(!take(5000));
    feedback = (feedback_state_t){0};
}

int main(void)
{
    check_volume_preview();
    check_stream();
    check_trial();
    waveform(FEEDBACK_TEST);
    waveform(FEEDBACK_VOLUME);
    waveform(FEEDBACK_KEY);
    waveform(FEEDBACK_SAVED);
    settings_init(&model);
    settings_data_t * d                = &model.data;
    d->audio.status                    = AUDIO_READY;
    d->playback                        = PLAYBACK_MATCH;
    d->values[KEY_SOUND_VOLUME].number = 55;
    d->values[KEY_SOUND_KEYS].number   = 0;
    d->values[KEY_SOUND_SYSTEM].number = 1;
    assert(settings_input(&model, NAV_DOWN) && take(100) == FEEDBACK_NONE);
    assert(settings_home[model.home] == PAGE_SOUND);
    assert(settings_input(&model, NAV_ENTER) && !take(200));
    assert(settings_select(&model, SOUND_KEYS) && settings_input(&model, NAV_ENTER));
    assert(take(400) == FEEDBACK_KEY && !take(401));
    assert(settings_input(&model, NAV_DOWN) && !take(450));
    assert(settings_input(&model, NAV_UP) && !take(540));
    assert(settings_input(&model, NAV_DOWN) && !take(630));
    assert(settings_input(&model, NAV_UP) && take(770) == FEEDBACK_KEY);
    assert(settings_input(&model, NAV_ENTER) && !take(800));
    assert(settings_input(&model, NAV_UP) && !take(1000));
    assert(sound_set_volume(&model, 60) && !take(1200) && !take(1359));
    assert(take(1360) == FEEDBACK_VOLUME);
    assert(sound_set_volume(&model, 60) && !take(1400));
    assert(settings_select(&model, SOUND_SYSTEM) && settings_input(&model, NAV_ENTER) && !take(1600));
    assert(sound_set_volume(&model, 70) && !take(1800));
    assert(take(1960) == FEEDBACK_VOLUME); /* Not gated by the system prompt preference. */
    assert(settings_select(&model, SOUND_SYSTEM) && settings_input(&model, NAV_ENTER) && take(2000) == FEEDBACK_SAVED);
    assert(settings_input(&model, NAV_RIGHT) && !take(2200));
    settings_tick(&model, 500);
    assert(!take(2500));
    d->playback_busy = true;
    feedback_saved(d, KEY_DISPLAY_BRIGHTNESS, 70);
    assert(!take(3000));
    d->playback_busy = false;
    assert(take(3180) == FEEDBACK_SAVED);
    d->playback_busy = true;
    feedback_saved(d, KEY_DISPLAY_BRIGHTNESS, 70);
    assert(!take(4000));
    d->playback_busy = false;
    assert(!take(4301));
    d->playback_busy = true;
    feedback_saved(d, KEY_DISPLAY_BRIGHTNESS, 70);
    assert(!take(4350));
    d->audio_session++;
    d->playback_busy = false;
    assert(!take(4420));
    d->feedback = FEEDBACK_SAVED;
    assert(!feedback_take(&feedback, &model, false, 4500) && !take(4700));
    d->values[KEY_SOUND_MUTE].number = 1;
    assert(sound_set_volume(&model, 75) && !take(5000));
    d->values[KEY_SOUND_MUTE].number = 0;
    assert(sound_set_volume(&model, 0) && !take(5300));
    d->values[KEY_SOUND_VOLUME].number = 50;
    d->preferences.failed              = true;
    d->feedback                        = FEEDBACK_SAVED;
    assert(!take(5500));
    d->preferences.failed = false;
    d->playback           = PLAYBACK_WAIT;
    d->feedback           = FEEDBACK_SAVED;
    assert(!take(5800));
    d->playback = PLAYBACK_MATCH;
    assert(!take(6000));
    d->feedback = FEEDBACK_SAVED;
    assert(take(UINT32_MAX - 10) == FEEDBACK_SAVED);
    d->feedback = FEEDBACK_SAVED;
    assert(!take(12));
    return 0;
}
