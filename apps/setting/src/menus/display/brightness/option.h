#pragma once

#include "core/page.h"

static const settings_item_t brightness_option = {
    .key = KEY_DISPLAY_BRIGHTNESS, .label = "屏幕亮度", .kind = ITEM_LEVEL, .minimum = 5, .maximum = 100, .step = 5};
