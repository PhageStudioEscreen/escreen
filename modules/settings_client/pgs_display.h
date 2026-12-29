#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Optional Settings1 extension. No device paths cross the bus. A valid zero
 * is distinct from an unavailable observation. */
typedef struct
{
    uint64_t sequence;
    char driver[8], mode[12], status[24], readback[12], reason[40];
    bool valid, can_set, can_dim, can_off, has_request, has_observation;
    uint32_t max_raw, min_visible_raw, requested_raw, observed_raw;
} pgs_display_t;

/* Sequence is assigned by the publisher, not part of the payload. */
static inline bool pgs_display_equal(const pgs_display_t * a, const pgs_display_t * b)
{
    return a->valid == b->valid && a->can_set == b->can_set && a->can_dim == b->can_dim && a->can_off == b->can_off &&
           a->has_request == b->has_request && a->has_observation == b->has_observation && a->max_raw == b->max_raw &&
           a->min_visible_raw == b->min_visible_raw && a->requested_raw == b->requested_raw &&
           a->observed_raw == b->observed_raw && !strcmp(a->driver, b->driver) && !strcmp(a->mode, b->mode) &&
           !strcmp(a->status, b->status) && !strcmp(a->readback, b->readback) && !strcmp(a->reason, b->reason);
}
