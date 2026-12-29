#include "settings_model.h"

settings_audio_t * audio_state(settings_model_t * m)
{
    return m->page == PAGE_MICROPHONE ? &m->microphone : &m->sound;
}

bool audio_level_enabled(const settings_model_t * m)
{
    return m->page == PAGE_SOUND ||
           (mic_in_detail(m) && mic_input_available(m, m->microphone.focus) && !settings_number(m, KEY_MIC_AUTO_GAIN));
}

static void enter(settings_model_t * m)
{
    settings_audio_t * s = audio_state(m);
    *s                   = (settings_audio_t){0};
    m->tile              = AUDIO_LEVEL;
}

static bool select_item(settings_model_t * m, int index)
{
    settings_audio_t * s = audio_state(m);
    if(s->picking) return audio_devices_select(m, index);
    if(index < AUDIO_LEVEL || index > AUDIO_MUTE) return false;
    /* The left switch remembers the row to which Right should return. */
    s->mute_focus = index == AUDIO_MUTE;
    if(!s->mute_focus) m->tile = index;
    return true;
}

bool audio_set_level(settings_model_t * m, unsigned value)
{
    if(m->page == PAGE_MICROPHONE) return mic_set_gain(m, value);
    if(!settings_can_edit(m, KEY_SOUND_VOLUME) || m->page != PAGE_SOUND || audio_state(m)->picking ||
       !select_item(m, AUDIO_LEVEL))
        return false;
    settings_item_t item = settings_item(m, AUDIO_LEVEL);
    value                = settings_clamp_level(&item, value);
    value                = ((value + item.step / 2) / item.step) * item.step;
    /* Neither gain nor volume adjustment may silently clear mute. */
    m->write_failed = value != settings_number(m, item.key) && !settings_change(m, item.key, value);
    return !m->write_failed;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_audio_t * s = audio_state(m);
    if(s->picking) {
        audio_devices_input(m, key);
        return true;
    }
    if(key == NAV_BACK) return false;
    int focus = s->mute_focus ? AUDIO_MUTE : m->tile;
    if(key == NAV_UP || key == NAV_DOWN) {
        int step = key == NAV_UP ? -1 : 1;
        select_item(m, settings_cycle(focus, AUDIO_MUTE + 1, step));
    } else if(focus == AUDIO_LEVEL && (key == NAV_LEFT || key == NAV_RIGHT)) {
        settings_item_t item = settings_item(m, AUDIO_LEVEL);
        int value            = settings_number(m, item.key) + (key == NAV_LEFT ? -1 : 1) * item.step;
        audio_set_level(m, value < 0 ? 0 : value);
    } else if(key == NAV_LEFT) {
        select_item(m, AUDIO_MUTE);
    } else if(focus == AUDIO_MUTE && key == NAV_RIGHT) {
        s->mute_focus = false;
    } else if(focus == AUDIO_DEVICE && (key == NAV_ENTER || key == NAV_RIGHT)) {
        audio_devices_open(m);
    } else if(key == NAV_ENTER && focus != AUDIO_LEVEL) {
        setting_id_t id = focus == AUDIO_MUTE ? KEY_SOUND_MUTE : settings_item(m, focus).key;
        m->write_failed = !settings_change(m, id, !settings_number(m, id));
    }
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    bool changed         = bt_poll(&m->bt, elapsed_ms);
    settings_audio_t * s = audio_state(m);
    if(changed && s->picking) audio_devices_refresh(m);
    return changed;
}

const settings_controller_t audio_controller = {.enter = enter, .select = select_item, .input = input, .tick = tick};
