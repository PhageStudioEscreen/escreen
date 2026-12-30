#pragma once
#include <stdint.h>
#include <stdbool.h>

void theme_picker_init(const char * current, const char * warning);
void theme_picker_open(void);
void theme_picker_key(uint32_t key);
bool theme_picker_tick(void);
