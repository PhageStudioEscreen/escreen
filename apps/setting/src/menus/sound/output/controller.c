#include "settings_model.h"

int sound_current_output(const settings_model_t * m)
{
    if(m->data.audio.status) return MIC_NONE;
    int id = bt_output_id(&m->bt);
    return id == BT_SYSTEM_AUDIO ? SOUND_LOCAL : id;
}

bool sound_output_available(const settings_model_t * m, int id)
{
    if(m->data.audio.status) return false;
    const settings_bt_t * b = &m->bt;
    return id == SOUND_LOCAL || (b->backend && b->backend->set_audio_output && bt_can_play(&b->state, id));
}

bool sound_use_output(settings_model_t * m, int id)
{
    return sound_output_available(m, id) && bt_use_output(&m->bt, id == SOUND_LOCAL ? BT_SYSTEM_AUDIO : id);
}
