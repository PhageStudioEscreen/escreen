#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { TONE_LIMIT = 32, TONE_BARS = 56 };

typedef struct
{
    char file[256], title[256];
    bool custom;
    unsigned rate, channels, frames, duration_ms;
    uint8_t bars[TONE_BARS];
} tone_t;

/* Built once at startup; entries are immutable while the audio worker runs. */
void tones_scan(void);
int tones_count(void);
const tone_t * tone_at(int index);
int tone_index(const char * file);
FILE * tone_open(const tone_t * tone);
