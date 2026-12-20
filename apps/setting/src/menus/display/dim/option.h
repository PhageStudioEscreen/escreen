#pragma once

#include "menus/display/display.h"

static const settings_duration_t dim_times[] = {{15, "15 秒"},   {20, "20 秒"},   {25, "25 秒"},
                                                {30, "30 秒"},   {45, "45 秒"},   {60, "1 分钟"},
                                                {120, "2 分钟"}, {180, "3 分钟"}, [DISPLAY_DIM_NEVER] = {0, "永不"}};

static const settings_item_t dim_option = {.key       = KEY_DISPLAY_DIM,
                                           .label     = "变暗时间",
                                           .kind      = ITEM_DURATION,
                                           .durations = dim_times,
                                           .maximum   = DISPLAY_DIM_NEVER};
