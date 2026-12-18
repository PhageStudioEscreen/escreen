#pragma once

#include "core/page.h"

static const settings_item_t volume_option = {
    .key = KEY_SOUND_VOLUME, .label = "媒体音量", .kind = ITEM_LEVEL, .minimum = 0, .maximum = 100, .step = 5};
