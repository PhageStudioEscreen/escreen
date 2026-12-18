#include "settings_model.h"
#include "startup/option.h"
#include "order/option.h"
#include "visibility/option.h"
#include "info/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    return settings_choice(m, PAGE_APPS, KEY_APPS_STARTUP);
}

const settings_page_def_t apps_page = {
    .title   = "应用",
    .icon    = "apps",
    .summary = summary,
    .items   = {&startup_option, &order_option, &visibility_option, &info_option},
};
