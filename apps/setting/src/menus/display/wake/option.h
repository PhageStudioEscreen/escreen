#pragma once

#include "core/page.h"

static const settings_item_t wake_option = {
    .key = KEY_DISPLAY_WAKE, .label = "唤醒方式", .kind = ITEM_CHOICE, .options = {"任意键", "菜单键", "跟随键盘"}};
