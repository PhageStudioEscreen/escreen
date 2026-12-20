#include "settings_model.h"

#include <string.h>

static bool usable_local(const settings_model_t * m, int slot)
{
    if(slot < 0 || slot >= MIC_LOCAL_CAPACITY || !m->mic_filter.loaded) return false;
    const mic_capture_t * input = &m->data.capture[slot];
    if(!input->card || !input->card[0]) return false;
    for(unsigned i = 0; i < m->mic_filter.count; i++) {
        const mic_exclusion_t * rule = &m->mic_filter.excluded[i];
        if((rule->device < 0 || rule->device == input->device) && !strcmp(rule->card, input->card)) return false;
    }
    return true;
}

bool mic_input_available(const settings_model_t * m, int id)
{
    if(id >= MIC_LOCAL_BASE) return usable_local(m, id - MIC_LOCAL_BASE);
    return bt_can_capture(&m->bt.state, id);
}

bool mic_is_builtin(const settings_model_t * m, int id)
{
    return id >= MIC_LOCAL_BASE && mic_input_available(m, id) && m->data.capture[id - MIC_LOCAL_BASE].built_in;
}

int mic_current_input(const settings_model_t * m)
{
    int preferred = m->data.values[KEY_MIC_INPUT].number;
    if(mic_input_available(m, preferred)) return preferred;
    /* A capture PCM alone does not imply a microphone. Only fall back to
     * an eligible local source or a connected device with a capture profile. */
    for(int i = 0; i < MIC_LOCAL_CAPACITY; i++)
        if(usable_local(m, i)) return MIC_LOCAL_BASE + i;
    for(int i = 0; i < m->bt.state.count && i < BT_CAPACITY; i++)
        if(bt_can_capture(&m->bt.state, i)) return i;
    return MIC_NONE;
}

const char * mic_input_name(const settings_model_t * m, int id)
{
    if(!mic_input_available(m, id)) return "无可用麦克风";
    if(id < MIC_LOCAL_BASE) return bt_device_name(&m->bt.state.devices[id]);
    const mic_capture_t * input = &m->data.capture[id - MIC_LOCAL_BASE];
    return input->name && input->name[0] ? input->name : input->card;
}

bool mic_use_input(settings_model_t * m, int id)
{
    if(!mic_input_available(m, id)) return false;
    return mic_current_input(m) == id || m->backend->write(&m->data, KEY_MIC_INPUT, id);
}
