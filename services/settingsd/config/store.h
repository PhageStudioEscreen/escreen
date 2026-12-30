#pragma once

#include "config.h"
#include "panel.h"
#include "core/mic_config.h"

typedef enum { READY, RECOVERED, NEEDS_RESET, READ_ONLY, UNCERTAIN } store_state_t;

typedef struct
{
    preferences_t current;
    store_state_t state;
    const char *source, *reason;
    bool internal, readonly, keyboard_queries;
    mic_filter_t mic;
    panel_rule_t panel;
    uint64_t mount;
    int dir;
} store_t;

void store_load(store_t * s);
void store_close(store_t * s);
bool store_reload_needed(const store_t * s);
panel_rule_t store_panel_rule(void);
const char * store_prepare(store_t * s, preferences_t * candidate, bool reset);
const char * store_publish(store_t * s, const preferences_t * candidate, bool reset);

/* Trusted, single-component filenames owned by service modules only. */
file_status_t store_read_file(int parent, const char * name, char ** out);
const char * store_replace_file(const store_t * s, const char * name, const char * text);
