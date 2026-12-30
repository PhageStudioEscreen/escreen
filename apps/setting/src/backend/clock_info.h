#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { CLOCK_LEGACY, CLOCK_PROBING, CLOCK_OBSERVED } clock_mode_t;
typedef enum { LANGUAGE_UNKNOWN, LANGUAGE_ZH, LANGUAGE_EN } clock_language_t;
typedef enum { OBS_UNKNOWN, OBS_NO, OBS_YES } observation_t;
enum { ZONE_UTC, ZONE_SHANGHAI, ZONE_TOKYO, ZONE_COUNT, ZONE_UNKNOWN = ZONE_COUNT };

typedef struct
{
    clock_mode_t mode;
    clock_language_t desktop;
    bool factory;
    observation_t ntpd, kernel_sync, rtc;
    unsigned local_zone;
    bool available[ZONE_COUNT];
    int32_t offset[ZONE_COUNT];
} clock_info_t;

unsigned clock_zone_index(const char * id);
const char * clock_zone_id(unsigned zone);
void device_clock_read(clock_info_t * out);
void clock_observe(clock_info_t * out, const char * root, const char * config, int64_t instant);
