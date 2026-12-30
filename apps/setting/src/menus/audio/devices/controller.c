#include "settings_model.h"

int audio_current_device(const settings_model_t * m)
{
    return m->page == PAGE_MICROPHONE ? mic_current_input(m) : sound_current_output(m);
}

static bool available(const settings_model_t * m, int id)
{
    return m->page == PAGE_MICROPHONE ? mic_input_available(m, id) : sound_output_available(m, id);
}

static int position(const settings_audio_t * s, int id)
{
    for(int i = 0; i < s->count; i++)
        if(s->ids[i] == id) return i;
    return -1;
}

static void follow_focus(settings_audio_t * s)
{
    /* Pin the local device only when one actually exists. A Bluetooth-only
     * microphone list uses all four rows for its connected devices. */
    int pinned  = s->count && s->ids[0] >= BT_CAPACITY;
    int visible = AUDIO_VISIBLE_ROWS - pinned;
    int row     = position(s, s->focus) - pinned;
    if(row < s->top) s->top = row;
    if(row >= s->top + visible) s->top = row + 1 - visible;
    int last = s->count - AUDIO_VISIBLE_ROWS;
    if(s->top > last) s->top = last;
    if(s->top < 0) s->top = 0;
}

void audio_devices_refresh(settings_model_t * m)
{
    settings_audio_t * s = audio_state(m);
    if(m->data.audio.status) {
        audio_inventory_refresh(m);
        return;
    }
    s->count = 0;
    if(m->page == PAGE_MICROPHONE) {
        for(int slot = 0; slot < MIC_LOCAL_CAPACITY; slot++) {
            int id = MIC_LOCAL_BASE + slot;
            if(mic_input_available(m, id)) s->ids[s->count++] = id;
        }
    } else
        s->ids[s->count++] = SOUND_LOCAL;
    for(int id = 0; id < m->bt.state.count && id < BT_CAPACITY; id++)
        if(available(m, id)) s->ids[s->count++] = id;
    if(!s->count) {
        s->picking = s->mute_focus = false;
        s->focus                   = MIC_NONE;
        s->top                     = 0;
        return;
    }
    if(position(s, s->focus) < 0) {
        int active = audio_current_device(m);
        s->focus   = position(s, active) >= 0 ? active : s->ids[0];
        s->top     = 0;
    }
    follow_focus(s);
}

void audio_devices_open(settings_model_t * m)
{
    settings_audio_t * s = audio_state(m);
    s->picking           = true;
    if(m->data.audio.status) m->data.request_audio = true;
    s->focus = audio_current_device(m);
    s->top   = 0;
    audio_devices_refresh(m);
}

bool audio_devices_select(settings_model_t * m, int id)
{
    settings_audio_t * s = audio_state(m);
    if(m->data.audio.status) return audio_inventory_select(m, id);
    if(!available(m, id) || position(s, id) < 0) return false;
    s->focus = id;
    follow_focus(s);
    return true;
}

void audio_devices_input(settings_model_t * m, settings_key_t key)
{
    settings_audio_t * s = audio_state(m);
    if(m->data.audio.status) {
        audio_inventory_input(m, key);
        return;
    }
    if(key == NAV_UP || key == NAV_DOWN) {
        int row = settings_cycle(position(s, s->focus), s->count, key == NAV_UP ? -1 : 1);
        audio_devices_select(m, s->ids[row]);
    } else if(key == NAV_BACK || key == NAV_LEFT) {
        s->picking = false;
    } else if(key == NAV_ENTER) {
        /* Check the original slot again; never pair or reconnect from here. */
        m->write_failed = !sound_use_output(m, s->focus);
        if(m->write_failed)
            audio_devices_refresh(m);
        else
            s->picking = false;
    }
}
