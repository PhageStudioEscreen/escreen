#pragma once
#include "lvgl/lvgl.h"
#include <stdint.h>
#include <stdbool.h>

void theme_picker_init(lv_obj_t * theme, const char * current, const char * warning);
void theme_picker_open(void);
void theme_picker_key(uint32_t key);
bool theme_picker_transitioning(void);
bool theme_picker_tick(void);
