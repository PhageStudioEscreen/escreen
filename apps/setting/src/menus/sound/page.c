#include "settings_model.h"
#include "volume/option.h"
#include "output/option.h"
#include "keys/option.h"
#include "system/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    if(m->data.playback_busy) return "正在应用音量";
    if(m->data.audio.status && m->data.playback != PLAYBACK_MATCH) {
        if(m->data.playback == PLAYBACK_FAILED || m->data.playback == PLAYBACK_DIFFERENT) return "音量待核对";
        return settings_number(m, KEY_SOUND_MUTE) ? "静音偏好" : "媒体音量偏好";
    }
    return settings_number(m, KEY_SOUND_MUTE) ? "静音"
                                              : settings_percent(settings_number(m, KEY_SOUND_VOLUME), scratch);
}

static const char * status(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    return m->data.audio.status ? audio_inventory_summary(m, false) : bt_output_name(&m->bt);
}

static void resolve(const settings_model_t * m, settings_item_t * item)
{
    if(item->kind == ITEM_INFO) settings_readonly(item, status(m, NULL));
}

bool sound_set_volume(settings_model_t * m, unsigned value)
{
    return m->page == PAGE_SOUND && audio_set_level(m, value);
}

const settings_page_def_t sound_page = {
    .title      = "声音",
    .icon       = "sound",
    .summary    = summary,
    .status     = status,
    .items      = {[SOUND_VOLUME] = &volume_option,
                   [SOUND_OUTPUT] = &output_option,
                   [SOUND_KEYS]   = &keys_option,
                   [SOUND_SYSTEM] = &system_option},
    .resolve    = resolve,
    .controller = &audio_controller,
};
