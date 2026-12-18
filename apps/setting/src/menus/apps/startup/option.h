#pragma once

#include "core/page.h"

static const settings_item_t startup_option = {
    .key = KEY_APPS_STARTUP, .label = "开机进入", .kind = ITEM_CHOICE, .options = {"桌面", "键盘主题", "你好世界"}};
