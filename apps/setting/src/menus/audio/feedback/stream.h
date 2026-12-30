#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    void * pcm;
    long (*write)(void *, const int16_t *, unsigned);
    int (*prepare)(void *);
    int (*drain)(void *);
    void (*wait)(void *);
    bool (*cancelled)(void);
    uint32_t (*clock_ms)(void);
} feedback_stream_t;

bool feedback_stream(const feedback_stream_t * out, const int16_t * samples, unsigned frames, uint32_t start);
