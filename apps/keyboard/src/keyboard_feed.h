#pragma once
#include "pgs_keyboard.h"
#include <stdbool.h>
#include <stdint.h>

/* Subscribe only to what the constructed widgets actually use. */
typedef struct
{
    bool battery, keys;
    unsigned indicators;
} keyboard_needs_t;

/* The view only sees the latest value per indicator, not report IDs.
 * A reset takes effect before any values in the same frame. */
enum {
    KEYBOARD_MACRO   = 1u << 0,
    KEYBOARD_LAYER   = 1u << 1,
    KEYBOARD_LOCKS   = 1u << 2,
    KEYBOARD_OUTPUT  = 1u << 3,
    KEYBOARD_BATTERY = 1u << 4,
    KEYBOARD_WPM     = 1u << 5
};

enum { KEYBOARD_KEY_CAPACITY = PGS_KBD_KEY_LIMIT };

typedef struct
{
    bool reset, reset_live;
    unsigned updated;
    uint8_t macro, layer, wpm, charge, level;
    bool slot1, slot2, caps_lock, num_lock;
    uint8_t mode, target, outputs[6];
    uint8_t keys[KEYBOARD_KEY_CAPACITY];
    unsigned count;
} keyboard_frame_t;

bool keyboard_feed_start(keyboard_needs_t needs);
void keyboard_feed_stop(void);
void keyboard_feed_take(keyboard_frame_t * frame);
