#pragma once

#include <stdbool.h>

#define MIC_MODEL_191 "PhageStudio EScreen 1.91"

enum { MIC_EXCLUSIONS = 8, MIC_CARD_LENGTH = 64 };

typedef struct
{
    char card[MIC_CARD_LENGTH];
    int device; /* -1 matches every capture PCM on this card. */
} mic_exclusion_t;

typedef struct
{
    mic_exclusion_t excluded[MIC_EXCLUSIONS];
    unsigned count;
    bool loaded;
} mic_filter_t;

/* An unknown model applies every exclusion rather than enabling a broken input. */
bool mic_filter_parse(mic_filter_t * filter, const char * json, const char * model);
