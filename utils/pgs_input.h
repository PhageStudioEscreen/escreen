#pragma once
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

/* Call before starting the libinput threads, and on each DRM handover. */
void pgs_input_init(void);
void pgs_input_foreground(bool active);
bool pgs_input_blocked(uint64_t timestamp_us);
const char * pgs_input_keyboard_path(void);
const char * pgs_input_mouse_path(void);
typedef struct
{
    int fd;
    time_t retry;
} pgs_input_reader_t;

/* Initialize fd to -1. Returns 1 for a key, 0 for no input and -1 if the
 * reader lost sync and the application should discard held keys. */
int pgs_input_next_key(pgs_input_reader_t * reader, struct input_event * ev);
