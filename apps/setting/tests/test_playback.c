#include "backend/device/playback.h"
#include "settings_model.h"

#include <assert.h>
#include <string.h>

typedef struct
{
    mixer_values_t actual;
    bool fail_read, fail_gate, fail_level, one_side, stale_after_level, stale;
    char trace[16];
    size_t count;
} fake_t;

static bool readback(void * arg, mixer_values_t * v)
{
    fake_t * f = arg;
    *v         = f->actual;
    return !f->fail_read;
}

static bool level(void * arg, long value)
{
    fake_t * f           = arg;
    f->trace[f->count++] = 'L';
    if(f->fail_level) return false;
    f->actual.left = value;
    if(!f->one_side) f->actual.right = value;
    if(f->stale_after_level) f->stale = true;
    return true;
}

static bool gate(void * arg, bool muted)
{
    fake_t * f           = arg;
    f->trace[f->count++] = muted ? 'M' : 'U';
    if(f->fail_gate) return false;
    f->actual.gated = muted;
    return true;
}

static bool current(void * arg)
{
    return !((fake_t *)arg)->stale;
}

static void check_curve(void)
{
    /* UI steps from 0 to 100 inclusive. Only the mixer uses these units. */
    const long raw[] = {0, 17, 36, 47, 55, 61, 67, 71, 75, 78, 81, 83, 86, 88, 90, 92, 94, 95, 97, 99, 100};
    for(unsigned i = 0; i < sizeof(raw) / sizeof(raw[0]); i++) {
        fake_t f               = {.actual = {0, 0, true}};
        const playback_io_t io = {&f, readback, level, gate, current};
        playback_target_t t    = {5 * i, false};
        assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH);
        assert(f.actual.left == raw[i] && f.actual.right == raw[i] && f.actual.gated == (i == 0));
        size_t writes = f.count;
        assert(playback_transfer(&io, t, false) == PLAYBACK_MATCH && f.count == writes);
        assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && f.count == writes);
    }
}

static void check_mixer(void)
{
    fake_t f               = {.actual = {100, 100, false}};
    const playback_io_t io = {&f, readback, level, gate, current};
    playback_target_t t    = {45, false};
    assert(playback_transfer(&io, t, false) == PLAYBACK_DIFFERENT && !f.count);
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && f.actual.left == 78 && f.actual.right == 78);
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && f.count == 1);
    t.muted = true;
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && !strcmp(f.trace, "LML"));
    t.volume = 85;
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && f.count == 3 && !f.actual.left && !f.actual.right &&
           f.actual.gated);
    t.muted = false;
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && !strcmp(f.trace, "LMLLU"));
    assert(!f.actual.gated && f.actual.left == 95 && f.actual.right == 95);
    t.volume = 0;
    assert(playback_transfer(&io, t, true) == PLAYBACK_MATCH && f.actual.gated && !f.actual.left);
    t.volume = 101;
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && f.actual.gated);

    /* A partial readback, failure or superseded target never opens the gate. */
    t.volume = 60;
    f        = (fake_t){.actual = {0, 0, true}, .one_side = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && f.actual.gated);
    f = (fake_t){.actual = {0, 0, true}, .fail_level = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && f.actual.gated);
    f = (fake_t){.actual = {0, 0, true}, .stale_after_level = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && !strcmp(f.trace, "L") && f.actual.gated);
    f = (fake_t){.actual = {55, 55, false}, .fail_read = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && !f.count);
    t.muted = true;
    f       = (fake_t){.actual = {55, 55, false}, .fail_level = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && f.actual.gated);
    f = (fake_t){.actual = {55, 55, false}, .fail_gate = true};
    assert(playback_transfer(&io, t, true) == PLAYBACK_FAILED && !f.actual.left && !f.actual.right);
}

int main(void)
{
    check_curve();
    check_mixer();
    static settings_model_t m;
    settings_init(&m);
    m.data.audio.status = AUDIO_READY;
    m.data.playback     = PLAYBACK_DIFFERENT;
    while(m.home < HOME_COUNT && settings_home[m.home] != PAGE_SOUND) m.home++;
    assert(m.home < HOME_COUNT && settings_input(&m, NAV_ENTER));
    assert(!strcmp(settings_pages[PAGE_SOUND]->title, "声音"));
    m.data.preferences.busy = true;
    assert(settings_input(&m, NAV_SCAN) && !m.data.request_playback);
    m.data.preferences.busy = false;
    assert(settings_input(&m, NAV_SCAN) && m.data.request_playback);
    assert(settings_tick(&m, 10) && !m.data.request_playback && m.data.playback == PLAYBACK_MATCH);
    assert(settings_select(&m, SOUND_MUTE) && settings_input(&m, NAV_ENTER));
    assert(settings_number(&m, KEY_SOUND_MUTE));
    assert(sound_set_volume(&m, 68) && settings_number(&m, KEY_SOUND_VOLUME) == 70);
    assert(settings_number(&m, KEY_SOUND_MUTE));
    assert(settings_input(&m, NAV_UP) && settings_input(&m, NAV_ENTER));
    assert(!settings_number(&m, KEY_SOUND_MUTE) && settings_number(&m, KEY_SOUND_VOLUME) == 70);
    assert(settings_input(&m, NAV_BACK) && m.page == PAGE_HOME);
    return 0;
}
