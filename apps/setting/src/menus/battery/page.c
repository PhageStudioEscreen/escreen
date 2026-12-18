#include "settings_model.h"
#include <stdio.h>
#include "level/option.h"
#include "charging/option.h"
#include "warning/option.h"
#include "saver/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    snprintf(scratch, SETTINGS_SUMMARY_SIZE, "%s · %s", settings_text(m, KEY_BATTERY_LEVEL),
             settings_text(m, KEY_BATTERY_CHARGING));
    return scratch;
}

const settings_page_def_t battery_page = {
    .title   = "电池",
    .icon    = "battery",
    .summary = summary,
    .items   = {&level_option, &charging_option, &warning_option, &saver_option},
};
