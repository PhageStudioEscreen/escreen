#include "settings_model.h"
#include "model/option.h"
#include "processor/option.h"
#include "memory/option.h"
#include "kernel/option.h"

const settings_page_def_t more_about_page = {
    .title     = "本机信息",
    .list_rows = TILE_COUNT,
    .items     = {&model_option, &processor_option, &memory_option, &kernel_option},
};
