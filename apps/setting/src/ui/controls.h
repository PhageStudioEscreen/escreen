#pragma once

#include "ui/radio.h"

enum { UI_TRACK_X = 134, UI_TRACK_WIDTH = 184, UI_PAIRS_READONLY = -2 };

typedef struct
{
    lv_obj_t * line[TILE_COUNT];
    lv_obj_t * focus[TILE_COUNT];
    lv_obj_t * divider[2];
} ui_pairs_t;

/* Pass -1 for all active rows, UI_PAIRS_READONLY for a static information page. */
void ui_pairs_create(ui_pairs_t * rows, int disabled);
void ui_pairs_focus(const ui_pairs_t * rows, int focus);
/* Place over a custom track. A NULL event callback makes the slider read-only. */
lv_obj_t * ui_level_slider(lv_obj_t * line, int row, lv_event_cb_t event);
