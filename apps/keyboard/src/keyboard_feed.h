#pragma once
#include "pgs_escreen_reports.h"

/* Subscribe to what the constructed widgets actually use. Battery is
 * service telemetry; keys and theme state need private input reports. */
typedef struct
{
    bool battery, keys, state;
} keyboard_needs_t;

/* State fields coalesce by command. The local-only animation queue drops
 * whole events on overflow; no report can desynchronise the next one. */
typedef struct
{
    bool reset;
    uint8_t updated, fields[6][8];
    uint8_t keys[64];
    unsigned count;
} keyboard_batch_t;

void keyboard_feed_start(keyboard_needs_t needs);
void keyboard_feed_stop(void);
void keyboard_feed_take(keyboard_batch_t * batch);
