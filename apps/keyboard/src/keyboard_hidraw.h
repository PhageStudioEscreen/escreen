#pragma once
#include "pgs_escreen_reports.h"

/* State fields coalesce by command. The local-only animation queue drops
 * whole events on overflow; no report can desynchronise the next one. */
typedef struct
{
    bool reset;
    uint8_t updated, fields[6][8];
    uint8_t keys[64];
    unsigned count;
} keyboard_batch_t;

void keyboard_batch_receive(keyboard_batch_t * batch, const uint8_t * report, size_t size);
void keyboard_hidraw_init(void);
void keyboard_hidraw_close(void);
void keyboard_hidraw_take(keyboard_batch_t * batch);
