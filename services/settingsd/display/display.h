#pragma once

#include "store.h"
#include "activity.h"
#include <glib.h>

typedef struct
{
    GMutex mutex;
    int wake_fd;
    gint * inhibit_queries;
    GThread * thread;
    bool running, automatic, supervised, provisional, blank_pending;
    preferences_t prefs;
    panel_rule_t rule;
    panel_t panel;
    activity_t input;
    pgs_display_t snapshot;
    int64_t next_probe, suspend_offset;
    int heartbeat;
} display_t;

void display_start(display_t * d, const store_t * s, int heartbeat, gint * inhibit_queries);
bool display_stop(display_t * d);
bool display_prepare(display_t * d, const preferences_t * candidate);
void display_finish(display_t * d, const store_t * s, bool success);
pgs_display_t display_snapshot(display_t * d);
unsigned display_target(panel_rule_t rule, const preferences_t * p, uint64_t idle_us, bool dim, bool off);
