#pragma once

#include "core/page.h"

enum { KEYBOARD_DEVICE, KEYBOARD_LINK, KEYBOARD_FEATURES, KEYBOARD_STATS, KEYBOARD_PAGES };
enum { KEYBOARD_TAB_BASE = TILE_COUNT };

typedef struct
{
    keyboard_info_t info;
    uint32_t elapsed_ms;
    int page;
    char values[TILE_COUNT][64];
} settings_keyboard_t;

extern const char * const keyboard_feature_names[KBD_CAPS];
uint32_t keyboard_payload_bytes_per_second(const keyboard_info_t * info, int dir);
