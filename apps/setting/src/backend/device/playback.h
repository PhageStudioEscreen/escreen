#pragma once

#include "backend/playback.h"

typedef struct
{
    long left, right;
    bool gated;
} mixer_values_t;

typedef struct
{
    void * context;
    bool (*read)(void *, mixer_values_t *);
    bool (*levels)(void *, long);
    bool (*gate)(void *, bool);
    bool (*current)(void *);
} playback_io_t;

playback_status_t playback_transfer(const playback_io_t * io, playback_target_t target, bool apply);
playback_status_t device_playback(const audio_inventory_t * list, playback_target_t target, bool apply,
                                  const int * generation, int expected);
