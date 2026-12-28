#pragma once

#include "tones.h"
#include "pgs_utils.h"

void tone_page_init(lv_obj_t * screen);
void tone_page_open(int current);
void tone_page_close(void);
bool tone_page_visible(void);
void tone_page_tick(void);
/* A non-NULL result is the user's explicit choice, not a preview. */
const tone_t * tone_page_input(lv_obj_t * obj, uint32_t key);
