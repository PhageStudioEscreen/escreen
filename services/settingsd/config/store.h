#pragma once

#include "config.h"
#include "core/mic_config.h"

typedef enum { READY, RECOVERED, NEEDS_RESET, READ_ONLY, UNCERTAIN } store_state_t;

typedef struct
{
    preferences_t current;
    store_state_t state;
    const char *source, *reason;
    bool internal, readonly;
    mic_filter_t mic;
    uint64_t mount;
    int dir;
} store_t;

void store_load(store_t * s);
void store_close(store_t * s);
bool store_reload_needed(const store_t * s);
const char * store_commit(store_t * s, const preferences_t * next, bool reset);
