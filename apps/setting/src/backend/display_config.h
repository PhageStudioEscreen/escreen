#pragma once

#include <stdint.h>

enum { DISPLAY_DIM_MAX_PERCENT = 60 };

/* Keep the exact ratio at the last explicit dim adjustment. Repeatedly
 * scaling the rounded reading would lose precision at low brightness. */
typedef struct
{
    uint8_t screen, dim;
} display_dim_ratio_t;

static inline unsigned display_dim_limit(unsigned brightness)
{
    return brightness * DISPLAY_DIM_MAX_PERCENT / 100;
}

static inline unsigned display_scaled_dim(unsigned brightness, display_dim_ratio_t ratio)
{
    unsigned limit = display_dim_limit(brightness);
    if(!limit) return 0;
    if(!ratio.screen) return 1;
    unsigned level = (brightness * ratio.dim + ratio.screen / 2) / ratio.screen;
    if(level > limit) return limit;
    return level ? level : 1;
}
