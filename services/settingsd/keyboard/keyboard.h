#pragma once
#include "pgs_keyboard.h"
#include <glib.h>
#include <sys/types.h>

typedef struct
{
    GMutex lock;
    GThread * thread;
    int wake, gate, stream;
    pid_t pid;
    unsigned streams;
    uint64_t stream_serial;
    bool stop, enabled, internal;
    gint off;
    uint64_t reset;
    unsigned requested;
    pgs_keyboard_t published;
    int64_t sampled_at;
} keyboard_t;

void keyboard_init(keyboard_t * k);
void keyboard_reset(keyboard_t * k, bool enabled, bool internal);
void keyboard_close(keyboard_t * k);
pgs_keyboard_t keyboard_snapshot(keyboard_t * k);
const char * keyboard_request(keyboard_t * k, uint64_t generation, const char * name);

void keyboard_wake(keyboard_t * k);
const char * keyboard_stream_open(keyboard_t * k, pid_t pid, uint64_t generation, unsigned streams, int * channel);
/* Caller holds k->lock. */
void keyboard_stream_close(keyboard_t * k);
void keyboard_stream_send(keyboard_t * k, uint64_t serial, const pgs_keyboard_events_t * events);
