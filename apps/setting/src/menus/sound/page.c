#include "settings_model.h"
#include "volume/option.h"
#include "mute/option.h"
#include "keys/option.h"
#include "system/option.h"
#include <stdio.h>

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    return settings_number(m, KEY_SOUND_MUTE) ? "静音"
                                              : settings_percent(settings_number(m, KEY_SOUND_VOLUME), scratch);
}

static const char * status(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    snprintf(scratch, SETTINGS_SUMMARY_SIZE, "音频输出  ·  %s", bt_output_name(&m->bt));
    return scratch;
}

const settings_page_def_t sound_page = {
    .title   = "声音",
    .icon    = "sound",
    .summary = summary,
    .status  = status,
    .items   = {&volume_option, &mute_option, &keys_option, &system_option},
};
