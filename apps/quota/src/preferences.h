#pragma once
#include <stdbool.h>
#include <time.h>

typedef struct
{
    bool sound, recovery, quiet[2];
    int days, saturday, work[2], from[2], to[2];
} quota_prefs_t;

const quota_prefs_t * prefs_get(void);
void prefs_load(void);
bool prefs_save(const quota_prefs_t * value);
bool prefs_quiet(const quota_prefs_t * value, time_t now);
int prefs_saturday(time_t now);
