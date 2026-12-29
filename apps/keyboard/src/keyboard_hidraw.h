#pragma once
#include "keyboard_feed.h"
#include "pgs_escreen_reports.h"

/* State fields coalesce by command. The local-only animation queue drops
 * whole events on overflow; no report can desynchronise the next one. */
typedef struct
{
    bool reset;
    uint8_t updated, fields[id_scr_get_wpm - id_scr_get_macro + 1][8];
    uint8_t charge, level;
    uint8_t keys[KEYBOARD_KEY_CAPACITY];
    unsigned count;
} keyboard_batch_t;

unsigned keyboard_indicator(uint8_t command);
void keyboard_batch_receive(keyboard_batch_t * batch, const uint8_t * report, size_t size);
void keyboard_batch_export(const keyboard_batch_t * batch, keyboard_frame_t * frame);
