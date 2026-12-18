#include "settings_model.h"
#include "output/option.h"
#include "keys/option.h"
#include "long_press/option.h"
#include "theme/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    return settings_text(m, KEY_OUTPUT_CURRENT);
}

const settings_page_def_t keyboard_page = {
    .title   = "键盘",
    .icon    = "keyboard",
    .summary = summary,
    .items   = {&output_option, &keys_option, &long_press_option, &theme_option},
};
