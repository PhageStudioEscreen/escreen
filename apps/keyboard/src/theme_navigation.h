#pragma once
#include "lvgl/lvgl.h"

typedef enum { THEME_CAROUSEL, THEME_SCAN, THEME_DESKTOP } theme_focus_t;

/* The carousel wraps. The toolbar has hard edges and keeps the preview. */
static inline unsigned theme_neighbor(unsigned selected, unsigned count, bool next)
{
    if(count < 2) return 0;
    if(next) return selected + 1 == count ? 0 : selected + 1;
    return selected ? selected - 1 : count - 1;
}

static inline theme_focus_t theme_move(theme_focus_t focus, unsigned * selected, unsigned count, uint32_t key)
{
    if(key == LV_KEY_UP && focus == THEME_CAROUSEL) return THEME_SCAN;
    if(key == LV_KEY_DOWN && count) return THEME_CAROUSEL;
    if(key != LV_KEY_LEFT && key != LV_KEY_RIGHT) return focus;
    if(focus != THEME_CAROUSEL) return key == LV_KEY_LEFT ? THEME_SCAN : THEME_DESKTOP;
    *selected = theme_neighbor(*selected, count, key == LV_KEY_RIGHT);
    return focus;
}
