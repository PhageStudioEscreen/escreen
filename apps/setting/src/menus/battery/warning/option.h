#pragma once

#include "core/page.h"

static const settings_item_t warning_option = {
    .key = KEY_BATTERY_WARNING, .label = "低电量提醒", .kind = ITEM_CHOICE, .options = {"关闭", "10%", "20%", "30%"}};
