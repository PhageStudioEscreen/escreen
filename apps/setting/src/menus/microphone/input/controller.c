#include "settings_model.h"

#include <string.h>

bool mic_card_allowed(const mic_filter_t * filter, const char * card, int device)
{
    if(!filter->loaded || !card || !*card) return false;
    for(unsigned i = 0; i < filter->count; i++) {
        const mic_exclusion_t * rule = &filter->excluded[i];
        if((rule->device < 0 || rule->device == device) && !strcmp(rule->card, card)) return false;
    }
    return true;
}

static bool usable_local(const settings_model_t * m, int slot)
{
    if(slot < 0 || slot >= MIC_LOCAL_CAPACITY) return false;
    const mic_capture_t * input = &m->data.capture[slot];
    return mic_card_allowed(&m->mic_filter, input->card, input->device);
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
    return mic_current_input(m) == id || settings_change(m, KEY_MIC_INPUT, id);
}

bool mic_same_input(const audio_pcm_t * a, const audio_pcm_t * b)
{
    return a->capture && b->capture && a->instance && a->instance == b->instance && a->node_time == b->node_time &&
           a->index == b->index && a->device == b->device && !strcmp(a->card, b->card);
}

bool mic_adjust(settings_model_t * m, input_op_t op, unsigned value)
{
    settings_audio_t * s    = &m->microphone;
    const audio_pcm_t * pcm = &s->pcm;
    if(m->data.audio_suspended || m->page != PAGE_MICROPHONE || !s->pcm_detail || m->data.input_command.op ||
       m->data.audio.status != AUDIO_READY || m->data.audio.partial ||
       !mic_card_allowed(&m->mic_filter, pcm->card, pcm->device) || s->focus < 0 || s->focus >= s->count ||
       s->ids[s->focus] >= m->data.audio.count || !mic_same_input(pcm, &m->data.audio.items[s->ids[s->focus]]))
        return false;
    if(op == INPUT_SET_GAIN) {
        if(!pcm->input.gain || pcm->input.automatic || value > 100 || value % 5 || value == pcm->input.percent)
            return false;
    } else if(op != INPUT_SET_MUTE || !pcm->input.gate || value > 1 || value == pcm->input.muted)
        return false;
    m->data.input_failed  = false;
    m->data.input_command = (input_command_t){.target = *pcm, .op = op, .value = value};
    m->data.request_audio = true;
    return true;
}

int mic_filtered_count(const settings_model_t * m)
{
    const audio_inventory_t * list = &m->data.audio;
    if(m->page != PAGE_MICROPHONE || !m->mic_filter.loaded || list->status != AUDIO_READY || list->partial) return 0;
    int count = 0;
    for(int i = 0; i < list->count; i++) {
        const audio_pcm_t * pcm = &list->items[i];
        if(pcm->capture && !mic_card_allowed(&m->mic_filter, pcm->card, pcm->device)) count++;
    }
    return count;
}
