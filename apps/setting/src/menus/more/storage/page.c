#include "settings_model.h"
#include "system/option.h"
#include "data/option.h"
#include "free/option.h"
#include "cache/option.h"

const settings_page_def_t more_storage_page = {
    .title = "存储空间",
    .items = {&system_option, &data_option, &free_option, &cache_option},
};
