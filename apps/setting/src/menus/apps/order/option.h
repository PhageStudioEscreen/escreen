#pragma once

#include "core/page.h"

static const settings_item_t order_option = {
    .key = KEY_APPS_ORDER, .label = "桌面排序", .kind = ITEM_CHOICE, .options = {"默认顺序", "使用频率", "名称"}};
