#include "settings_model.h"
#include "gain/option.h"
#include "auto_gain/option.h"
#include "echo_cancellation/option.h"
#include "noise_reduction/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    if(m->data.audio.status) return audio_inventory_summary(m, true);
    int id = mic_current_input(m);
    if(id == MIC_NONE) return "无可用麦克风";
    if(settings_number(m, KEY_MIC_MUTE)) return "已静音";
    return mic_input_name(m, id);
}

bool mic_in_detail(const settings_model_t * m)
{
    return m->page == PAGE_MICROPHONE && m->microphone.count > 0 && !m->microphone.picking;
}

int mic_settings_device(const settings_model_t * m)
{
    return mic_in_detail(m) ? m->microphone.focus : mic_current_input(m);
}

uint8_t mic_control_value(const settings_model_t * m, int id, setting_id_t key)
{
    if(!mic_input_available(m, id)) return 0;
    if(key == KEY_MIC_GAIN) return m->data.mic_gain[id];
    if(!mic_is_builtin(m, id)) return 0;
    const mic_processing_t * dsp = &m->data.mic_processing[id - MIC_LOCAL_BASE];
    switch(key) {
        case KEY_MIC_AUTO_GAIN: return dsp->agc;
        case KEY_MIC_ECHO_CANCELLATION: return dsp->aec;
        case KEY_MIC_NOISE_REDUCTION: return dsp->ans;
        default: return 0;
    }
}

static bool allowed(const settings_model_t * m, int row)
{
    int id = m->microphone.focus;
    if(!mic_in_detail(m) || !mic_input_available(m, id)) return false;
    if(row == MIC_GAIN) return !mic_control_value(m, id, KEY_MIC_AUTO_GAIN);
    return row >= MIC_AUTO_GAIN && row <= MIC_NOISE_REDUCTION && mic_is_builtin(m, id);
}

static bool write_control(settings_model_t * m, int row, unsigned value)
{
    if(!allowed(m, row)) return false;
    int id           = m->microphone.focus;
    setting_id_t key = settings_item(m, row).key;
    m->write_failed  = mic_control_value(m, id, key) != value &&
                      (!m->backend->write_mic || !m->backend->write_mic(&m->data, id, key, value));
    return !m->write_failed;
}

bool mic_set_gain(settings_model_t * m, unsigned value)
{
    if(!allowed(m, MIC_GAIN)) return false;
    m->tile       = MIC_GAIN;
    value         = settings_clamp_level(&gain_option, value);
    unsigned step = gain_option.step;
    return write_control(m, MIC_GAIN, (value + step / 2) / step * step);
}

static void detail_input(settings_model_t * m, settings_key_t key)
{
    settings_audio_t * s = &m->microphone;
    if(key == NAV_BACK || !mic_input_available(m, s->focus)) {
        s->picking = true;
        audio_devices_refresh(m);
    } else if(key == NAV_UP || key == NAV_DOWN) {
        if(!mic_is_builtin(m, s->focus)) return;
        int step = key == NAV_UP ? -1 : 1;
        do {
            m->tile = settings_cycle(m->tile, TILE_COUNT, step);
        } while(!allowed(m, m->tile));
    } else if(m->tile == MIC_GAIN && (key == NAV_LEFT || key == NAV_RIGHT)) {
        int gain = mic_control_value(m, s->focus, KEY_MIC_GAIN) + (key == NAV_LEFT ? -1 : 1) * gain_option.step;
        mic_set_gain(m, gain < 0 ? 0 : gain);
    } else if(m->tile != MIC_GAIN && key == NAV_ENTER) {
        setting_id_t control = settings_item(m, m->tile).key;
        write_control(m, m->tile, !mic_control_value(m, s->focus, control));
    }
}

/* Also detect a capture profile disappearing while its Bluetooth link
 * remains up. The editor must close even if the slot count hasn't changed. */
static uint64_t input_mask(const settings_model_t * m)
{
    _Static_assert(MIC_SOURCE_COUNT <= 64, "Microphone slot mask too small");
    uint64_t mask = 0;
    for(int i = 0; i < MIC_SOURCE_COUNT; i++)
        if(mic_input_available(m, i)) mask |= UINT64_C(1) << i;
    return mask;
}

static void enter(settings_model_t * m)
{
    m->microphone = (settings_audio_t){.input_mask = input_mask(m)};
    audio_devices_open(m);
}

static bool select_item(settings_model_t * m, int index)
{
    settings_audio_t * s = &m->microphone;
    if(m->data.audio.status) return audio_inventory_select(m, index);
    if(mic_in_detail(m)) {
        if(!allowed(m, index)) return false;
        m->tile = index;
        return true;
    }
    if(!s->count || mic_current_input(m) == MIC_NONE) return false;
    if(index != MIC_MUTE && !audio_devices_select(m, index)) return false;
    s->mute_focus = index == MIC_MUTE;
    return true;
}

static bool input(settings_model_t * m, settings_key_t key)
{
    settings_audio_t * s = &m->microphone;
    if(m->data.audio.status) return audio_inventory_input(m, key);
    if(mic_in_detail(m)) {
        detail_input(m, key);
        return true;
    }
    if(key == NAV_BACK) return false;
    if(!s->count || mic_current_input(m) == MIC_NONE) return true;
    if(key == NAV_LEFT)
        s->mute_focus = true;
    else if(key == NAV_UP || key == NAV_DOWN) {
        int i = 0;
        while(i < s->count && s->ids[i] != s->focus) i++;
        if(s->mute_focus) i = s->count;
        i = settings_cycle(i, s->count + 1, key == NAV_UP ? -1 : 1);
        select_item(m, i == s->count ? MIC_MUTE : s->ids[i]);
    } else if(s->mute_focus) {
        if(key == NAV_RIGHT)
            s->mute_focus = false;
        else if(key == NAV_ENTER)
            m->write_failed = !settings_change(m, KEY_MIC_MUTE, !settings_number(m, KEY_MIC_MUTE));
    } else if(key == NAV_RIGHT || key == NAV_ENTER) {
        if(!mic_input_available(m, s->focus)) {
            audio_devices_refresh(m);
        } else if(key == NAV_RIGHT || s->focus == mic_current_input(m)) {
            /* The gear edits this slot without switching the capture route. */
            s->picking = false;
            m->tile    = allowed(m, MIC_GAIN) ? MIC_GAIN : MIC_AUTO_GAIN;
        } else {
            m->write_failed = !mic_use_input(m, s->focus);
        }
    }
    return true;
}

static bool tick(settings_model_t * m, uint32_t elapsed_ms)
{
    settings_audio_t * s = &m->microphone;
    if(m->data.audio.status) {
        if(!m->data.audio_changed && !m->data.preferences_changed) return false;
        audio_inventory_refresh(m);
        return true;
    }
    bool changed  = bt_poll(&m->bt, elapsed_ms);
    uint64_t mask = input_mask(m);
    if(!changed && s->input_mask == mask) return false;
    s->input_mask = mask;
    /* Never transfer an open editor (or a pending drag) to the fallback mic. */
    if(!mic_in_detail(m) || !mic_input_available(m, s->focus)) {
        s->picking = true;
        audio_devices_refresh(m);
    } else if(!allowed(m, m->tile)) {
        m->tile = allowed(m, MIC_GAIN) ? MIC_GAIN : MIC_AUTO_GAIN;
    }
    return true;
}

static const settings_controller_t controller = {.enter = enter, .select = select_item, .input = input, .tick = tick};

const settings_page_def_t microphone_page = {
    .title      = "麦克风",
    .icon       = "bluetooth/bt-mic.png",
    .summary    = summary,
    .items      = {[MIC_GAIN]              = &gain_option,
                   [MIC_AUTO_GAIN]         = &auto_gain_option,
                   [MIC_ECHO_CANCELLATION] = &echo_option,
                   [MIC_NOISE_REDUCTION]   = &noise_option},
    .controller = &controller,
};
