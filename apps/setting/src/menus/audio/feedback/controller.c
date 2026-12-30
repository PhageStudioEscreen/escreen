#include "menus/audio/feedback/feedback.h"
#include "settings_model.h"

void feedback_saved(settings_data_t * data, setting_id_t key, unsigned value)
{
    /* Turning an alert off must not make that alert play once more. */
    switch(key) {
        case KEY_SOUND_KEYS: data->feedback = value ? FEEDBACK_KEY : FEEDBACK_NONE; break;
        case KEY_SOUND_SYSTEM: data->feedback = value ? FEEDBACK_SAVED : FEEDBACK_NONE; break;
        case KEY_SOUND_MUTE: data->feedback = FEEDBACK_NONE; break;
        case KEY_SOUND_VOLUME: break; /* User adjustment has its own preview, never a second save chime. */
        case KEY_DISPLAY_BRIGHTNESS:
        case KEY_DISPLAY_DIM:
        case KEY_DISPLAY_TIMEOUT:
        case KEY_DISPLAY_DIM_LEVEL:
        case KEY_BATTERY_WARNING:
        case KEY_BATTERY_SAVER: data->feedback = FEEDBACK_SAVED; break;
        default: break;
    }
}

bool feedback_allowed(const settings_data_t * data, feedback_event_t event)
{
    if(event == FEEDBACK_NONE || data->audio_suspended || data->preferences.failed ||
       !data->values[KEY_SOUND_VOLUME].number || data->values[KEY_SOUND_MUTE].number)
        return false;
    if(data->audio.status && data->playback != PLAYBACK_MATCH) return false;
    if(event == FEEDBACK_VOLUME)
        return !data->preferences.busy && !data->preferences.dragging && !data->playback_busy &&
               (!data->audio.status || (data->audio.status == AUDIO_READY && !data->audio.partial));
    if(event == FEEDBACK_TEST)
        return !data->playback_busy && !data->preferences.busy && data->audio.status == AUDIO_READY;
    return data->values[event == FEEDBACK_KEY ? KEY_SOUND_KEYS : KEY_SOUND_SYSTEM].number != 0;
}

feedback_event_t feedback_take(feedback_state_t * state, settings_model_t * model, bool active, uint32_t now)
{
    settings_data_t * data   = &model->data;
    settings_audio_t * sound = &model->sound;
    if(state->session != data->audio_session) *state = (feedback_state_t){.session = data->audio_session};
    feedback_event_t event = data->feedback;
    data->feedback         = FEEDBACK_NONE;
    unsigned volume        = data->values[KEY_SOUND_VOLUME].number;
    bool adjusting = model->page == PAGE_SOUND && !sound->picking && !sound->mute_focus && model->tile == SOUND_VOLUME;
    if(sound->preview && adjusting) {
        state->pending  = FEEDBACK_VOLUME;
        state->released = sound->preview == VOLUME_RELEASE;
        state->volume   = volume;
        state->since    = now;
    }
    sound->preview = VOLUME_NONE;
    if(!active || data->audio_suspended || data->preferences.failed || data->preferences.dragging ||
       data->values[KEY_SOUND_MUTE].number || !volume) {
        state->pending = FEEDBACK_NONE;
        return FEEDBACK_NONE;
    }
    if(state->pending == FEEDBACK_VOLUME) {
        /* A slider release is final. For a key repeat burst only the most
         * recent step may sound. Never play against the previous mixer level. */
        uint32_t age = now - state->since;
        if(!adjusting || state->volume != volume || age > 900)
            state->pending = FEEDBACK_NONE;
        else {
            if((!state->released && age < VOLUME_SETTLE_MS) || data->preferences.busy || data->playback_busy)
                return FEEDBACK_NONE;
            state->pending = FEEDBACK_NONE;
            return feedback_allowed(data, FEEDBACK_VOLUME) ? FEEDBACK_VOLUME : FEEDBACK_NONE;
        }
    }
    if(data->preferences.busy) return FEEDBACK_NONE;
    if(event == FEEDBACK_SAVED) {
        state->pending = event;
        state->since   = now;
    }
    /* An acknowledgement may precede the mixer readback. Don't
     * retain navigation clicks or replay a late, superseded confirmation. */
    if(state->pending && now - state->since > 300) state->pending = FEEDBACK_NONE;
    if(data->playback_busy) return FEEDBACK_NONE;
    if(state->pending) {
        event          = state->pending;
        state->pending = FEEDBACK_NONE;
    }
    if(!feedback_allowed(data, event)) return FEEDBACK_NONE;
    if(state->played && now - state->last < (event == FEEDBACK_KEY ? 135u : 90u)) {
        /* A held key keeps extending this window. */
        if(event == FEEDBACK_KEY) state->last = now;
        return FEEDBACK_NONE;
    }
    state->played = true;
    state->last   = now;
    return event;
}
