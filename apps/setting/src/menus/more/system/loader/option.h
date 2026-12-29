#pragma once

#include "core/page.h"

static const settings_item_t loader_option = {
    .key = KEY_SYSTEM_LOADER, .label = "升级模式", .kind = ITEM_ACTION, .options = {"USB Loader"}};
