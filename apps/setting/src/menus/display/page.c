#include "settings_model.h"
#include "brightness/option.h"
#include "dim/option.h"
#include "timeout/option.h"
#include "wake/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    return settings_percent(settings_number(m, KEY_DISPLAY_BRIGHTNESS), scratch);
}

const settings_page_def_t display_page = {
    .title   = "显示",
    .icon    = "brightness",
    .summary = summary,
    .items   = {&brightness_option, &dim_option, &timeout_option, &wake_option},
};
