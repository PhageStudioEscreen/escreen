#pragma once

#include "core/page.h"

static const settings_item_t long_press_option = {.key     = KEY_KEYBOARD_LONG_PRESS,
                                                  .label   = "长按菜单键",
                                                  .kind    = ITEM_CHOICE,
                                                  .options = {"快捷设置", "返回桌面", "无操作"}};
