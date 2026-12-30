#pragma once

#include "backend/audio_inventory.h"

int capture_raw(unsigned percent, int minimum, int maximum);
unsigned capture_percent(int value, int minimum, int maximum);
bool capture_probe(audio_inventory_t * list, const mic_filter_t * filter, const input_command_t * command,
                   const int * cancel);
