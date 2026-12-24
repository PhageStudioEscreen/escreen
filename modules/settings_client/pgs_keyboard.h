#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* This is a telemetry snapshot. No key events, serial numbers or raw payloads. */
typedef enum { PGS_CHARGE_UNKNOWN, PGS_CHARGE_IDLE, PGS_CHARGE_ACTIVE } pgs_charge_t;
typedef enum { PGS_KBD_DETAILS, PGS_KBD_BATTERY, PGS_KBD_THEME, PGS_KBD_SCOPES } pgs_keyboard_scope_t;
typedef struct
{
    uint64_t sequence, generation;
    char port[32], instance[32], link[16], sample[8], reason[32];
    uint16_t protocol;
    uint8_t level;
    pgs_charge_t charge;
    bool valid, has_level, has_protocol;
} pgs_keyboard_t;

/* Sequence is assigned on publication, not on every poll or renewal. */
static inline bool pgs_keyboard_equal(const pgs_keyboard_t * a, const pgs_keyboard_t * b)
{
    return a->valid == b->valid && a->generation == b->generation && a->has_protocol == b->has_protocol &&
           a->protocol == b->protocol && a->has_level == b->has_level && a->level == b->level &&
           a->charge == b->charge && !strcmp(a->port, b->port) && !strcmp(a->instance, b->instance) &&
           !strcmp(a->link, b->link) && !strcmp(a->sample, b->sample) && !strcmp(a->reason, b->reason);
}
