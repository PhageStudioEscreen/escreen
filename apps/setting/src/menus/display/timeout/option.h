#pragma once

#include "menus/display/display.h"

static const settings_duration_t off_times[] = {{180, "3 分钟"},  {300, "5 分钟"},   {600, "10 分钟"},
                                                {900, "15 分钟"}, {1800, "30 分钟"}, [DISPLAY_OFF_NEVER] = {0, "永不"}};

static const settings_item_t timeout_option = {.key       = KEY_DISPLAY_TIMEOUT,
                                               .label     = "息屏时间",
                                               .kind      = ITEM_DURATION,
                                               .durations = off_times,
                                               .maximum   = DISPLAY_OFF_NEVER};
