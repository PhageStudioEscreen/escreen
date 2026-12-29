#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* This is a telemetry snapshot. No key events, serial numbers or raw payloads. */
typedef enum { PGS_CHARGE_UNKNOWN, PGS_CHARGE_IDLE, PGS_CHARGE_ACTIVE } pgs_charge_t;
typedef enum {
    PGS_KBD_DETAILS,
    PGS_KBD_BATTERY,
    PGS_KBD_THEME,
    PGS_KBD_INDICATORS,
    PGS_KBD_SCOPES
} pgs_keyboard_scope_t;
/* Optional status-v1 capability. A zero value is meaningful only when
 * its group is present. USB, screen, BLE1..3, 2.4 GHz in that order. */
enum {
    PGS_KBD_MACRO          = 1u << 0,
    PGS_KBD_LAYER          = 1u << 1,
    PGS_KBD_LOCKS          = 1u << 2,
    PGS_KBD_OUTPUT         = 1u << 3,
    PGS_KBD_ALL_INDICATORS = 15
};
enum { PGS_KBD_KEYS = 1, PGS_KBD_WPM = 2, PGS_KBD_LIVE_MASK = 3, PGS_KBD_KEY_LIMIT = 64 };
typedef struct
{
    uint8_t known, streams;
    uint8_t macro, slot1, slot2, layer, leds;
    uint8_t mode, target, outputs[6];
} pgs_keyboard_indicators_t;

/* Private, foreground-only events. Never serialized in GetSnapshot. */
typedef struct
{
    bool reset, has_wpm;
    uint8_t wpm, count, keys[PGS_KBD_KEY_LIMIT];
} pgs_keyboard_events_t;

typedef struct
{
    uint64_t sequence, generation;
    char port[32], instance[32], link[16], sample[8], reason[32];
    uint16_t protocol;
    uint8_t level;
    pgs_charge_t charge;
    bool valid, has_level, has_protocol, has_indicators;
    pgs_keyboard_indicators_t indicators;
} pgs_keyboard_t;

/* Sequence is assigned on publication, not on every poll or renewal. */
static inline bool pgs_keyboard_equal(const pgs_keyboard_t * a, const pgs_keyboard_t * b)
{
    return a->has_indicators == b->has_indicators &&
           (!a->has_indicators || !memcmp(&a->indicators, &b->indicators, sizeof(a->indicators))) &&
           a->valid == b->valid && a->generation == b->generation && a->has_protocol == b->has_protocol &&
           a->protocol == b->protocol && a->has_level == b->has_level && a->level == b->level &&
           a->charge == b->charge && !strcmp(a->port, b->port) && !strcmp(a->instance, b->instance) &&
           !strcmp(a->link, b->link) && !strcmp(a->sample, b->sample) && !strcmp(a->reason, b->reason);
}
