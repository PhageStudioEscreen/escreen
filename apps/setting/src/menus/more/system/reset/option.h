#pragma once

#include "core/page.h"

static const settings_item_t reset_option = {
    .key = KEY_SYSTEM_RESET, .label = "重置设置", .kind = ITEM_ACTION, .options = {"恢复默认设置"}};
