#pragma once
#include "keyboard_feed.h"

void keyboard_batch_receive(keyboard_batch_t * batch, const uint8_t * report, size_t size);
