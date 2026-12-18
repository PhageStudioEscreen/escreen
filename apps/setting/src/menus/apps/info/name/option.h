#pragma once

#include "core/page.h"

static const settings_item_t name_option = {.key     = KEY_APP_INFO_NAME,
                                            .label   = "应用名称",
                                            .kind    = ITEM_CHOICE,
                                            .options = {"你好世界", "键盘主题", "设置", "游戏"}};
