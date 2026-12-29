#pragma once

#include "core/page.h"

static const settings_item_t restart_option = {
    .key = KEY_SYSTEM_RESTART, .label = "重新启动", .kind = ITEM_ACTION, .options = {"正常模式"}};
