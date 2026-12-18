#pragma once

#include "core/page.h"

static const settings_item_t timeout_option = {.key     = KEY_DISPLAY_TIMEOUT,
                                               .label   = "自动熄屏",
                                               .kind    = ITEM_CHOICE,
                                               .options = {"30 秒", "1 分钟", "5 分钟", "永不"}};
