#pragma once

#include "core/page.h"

static const settings_item_t theme_option = {
    .key = KEY_KEYBOARD_THEME, .label = "键盘主题", .kind = ITEM_CHOICE, .options = {"默认", "极光", "纯黑"}};
