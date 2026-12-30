#pragma once

#include "core/mic_config.h"
#include <stdint.h>

/* Enumeration is not a route selection. Never persist the current card index. */
enum { AUDIO_PCM_LIMIT = 24 };
typedef enum { AUDIO_LEGACY, AUDIO_PROBING, AUDIO_READY, AUDIO_UNREADABLE } audio_probe_t;
typedef struct
{
    char card[MIC_CARD_LENGTH];
    uint8_t index, device;
    bool capture;
    uint64_t instance;  /* Identity of this sysfs PCM, never saved as a preference. */
    uint64_t node_time; /* A new devtmpfs node can reuse a sysfs inode number. */
    struct
    {
        bool gain, gate, muted, automatic;
        uint8_t percent;
    } input;
} audio_pcm_t;

typedef struct
{
    audio_probe_t status;
    int count;
    bool partial;
    audio_pcm_t items[AUDIO_PCM_LIMIT];
} audio_inventory_t;

typedef enum { INPUT_NO_WRITE, INPUT_SET_GAIN, INPUT_SET_MUTE } input_op_t;
typedef struct
{
    audio_pcm_t target;
    input_op_t op;
    uint8_t value;
} input_command_t;

void audio_read_inventory(audio_inventory_t * out, const char * root);
