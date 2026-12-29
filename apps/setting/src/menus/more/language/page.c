#include "settings_model.h"
#include "locale/option.h"
#include "auto_time/option.h"
#include "timezone/option.h"
#include "format/option.h"

const settings_page_def_t more_language_page = {
    .title     = "语言和时间",
    .list_rows = TILE_COUNT,
    .items     = {&locale_option, &auto_time_option, &timezone_option, &format_option},
};
