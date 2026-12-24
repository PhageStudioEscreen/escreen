#include "pgs_preferences.h"
#include <string.h>

const pref_field_t pref_fields[PREF_COUNT] = {
    [PREF_BRIGHTNESS]  = {"display.brightness", false},
    [PREF_DIM]         = {"display.dim_brightness", false},
    [PREF_DIM_TIMEOUT] = {"display.dim_timeout", false},
    [PREF_OFF_TIMEOUT] = {"display.off_timeout", false},
    [PREF_VOLUME]      = {"sound.volume", false},
    [PREF_MUTED]       = {"sound.muted", true},
    [PREF_KEYS]        = {"sound.key_tones", true},
    [PREF_PROMPTS]     = {"sound.prompt_tones", true},
    [PREF_WARNING]     = {"battery.warning_percent", false},
    [PREF_SAVER]       = {"battery.saver", true},
};

int pref_index(const char * name)
{
    for(int i = 0; i < PREF_COUNT; i++)
        if(!strcmp(name, pref_fields[i].name)) return i;
    return -1;
}

/* Preset order matches the UI. Zero is a valid (never) deadline, not a
 * terminator. Neither UI labels nor uint8_t indices cross the bus. */
static const uint16_t dim[] = {15, 20, 25, 30, 45, 60, 120, 180, 0};
static const uint16_t off[] = {180, 300, 600, 900, 1800, 0};

bool pref_seconds(int field, unsigned index, uint32_t * seconds)
{
    if(field == PREF_DIM_TIMEOUT && index < sizeof(dim) / sizeof(*dim))
        *seconds = dim[index];
    else if(field == PREF_OFF_TIMEOUT && index < sizeof(off) / sizeof(*off))
        *seconds = off[index];
    else
        return false;
    return true;
}

int pref_preset(int field, uint32_t seconds)
{
    uint32_t value;
    for(int i = 0; pref_seconds(field, i, &value); i++)
        if(value == seconds) return i;
    return -1;
}

bool pref_valid(const preferences_t * p)
{
    const uint32_t * v = p->value;
    for(int i = 0; i < PREF_COUNT; i++)
        if(pref_fields[i].boolean && v[i] > 1) return false;
    return v[PREF_BRIGHTNESS] >= 5 && v[PREF_BRIGHTNESS] <= 100 && !(v[PREF_BRIGHTNESS] % 5) && v[PREF_DIM] >= 1 &&
           v[PREF_DIM] <= v[PREF_BRIGHTNESS] * 60 / 100 && pref_preset(PREF_DIM_TIMEOUT, v[PREF_DIM_TIMEOUT]) >= 0 &&
           pref_preset(PREF_OFF_TIMEOUT, v[PREF_OFF_TIMEOUT]) >= 0 &&
           (!v[PREF_OFF_TIMEOUT] || v[PREF_DIM_TIMEOUT] < v[PREF_OFF_TIMEOUT]) && v[PREF_VOLUME] <= 100 &&
           !(v[PREF_VOLUME] % 5) && v[PREF_WARNING] <= 30 && !(v[PREF_WARNING] % 10);
}

unsigned pref_diff(const preferences_t * a, const preferences_t * b)
{
    unsigned mask = 0;
    for(int i = 0; i < PREF_COUNT; i++)
        if(a->value[i] != b->value[i]) mask |= PREF_BIT(i);
    return mask;
}
