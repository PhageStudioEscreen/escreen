#pragma once

#include "core/page.h"

static const settings_item_t dim_level_option = {.key     = KEY_DISPLAY_DIM_LEVEL,
                                                 .label   = "变暗亮度",
                                                 .kind    = ITEM_LEVEL,
                                                 .minimum = 1,
                                                 .maximum = DISPLAY_DIM_MAX_PERCENT,
                                                 .step    = 1};
