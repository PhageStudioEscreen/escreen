#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Indices are private to the library; only dotted names cross the bus. */
enum {
    PREF_BRIGHTNESS,
    PREF_DIM,
    PREF_DIM_TIMEOUT,
    PREF_OFF_TIMEOUT,
    PREF_VOLUME,
    PREF_MUTED,
    PREF_KEYS,
    PREF_PROMPTS,
    PREF_WARNING,
    PREF_SAVER,
    PREF_COUNT
};
#define PREF_BIT(i) (1u << (i))
#define PREF_ALL (PREF_BIT(PREF_COUNT) - 1)
#define PREF_LEVELS (PREF_BIT(PREF_BRIGHTNESS) | PREF_BIT(PREF_DIM))
#define PREF_BATTERY (PREF_BIT(PREF_WARNING) | PREF_BIT(PREF_SAVER))
#define PREF_SCHEMA 1u

typedef struct
{
    const char * name;
    bool boolean;
} pref_field_t;

typedef struct
{
    uint32_t value[PREF_COUNT];
    uint32_t revision;
} preferences_t;

extern const pref_field_t pref_fields[PREF_COUNT];
bool pref_seconds(int field, unsigned index, uint32_t * seconds);
int pref_preset(int field, uint32_t seconds);
int pref_index(const char * name);
bool pref_valid(const preferences_t * prefs);
unsigned pref_diff(const preferences_t * a, const preferences_t * b);
