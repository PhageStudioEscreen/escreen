#pragma once

#include "core/page.h"

static const settings_item_t gain_option = {
    .key = KEY_MIC_GAIN, .label = "输入增益", .kind = ITEM_LEVEL, .minimum = 0, .maximum = 100, .step = 5};
