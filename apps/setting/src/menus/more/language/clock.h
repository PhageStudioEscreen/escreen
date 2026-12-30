#pragma once
#include "core/page.h"

enum { CLOCK_LANGUAGE, CLOCK_NETWORK, CLOCK_ZONE, CLOCK_FORMAT };
typedef struct
{
    bool detail, twelve;
    int64_t instant;
    uint32_t elapsed;
} clock_page_t;

extern const settings_controller_t clock_controller;
const char * clock_language(const clock_info_t * info);
const char * clock_zone_name(unsigned zone);
const char * clock_process(const clock_info_t * info);
bool clock_text(const clock_info_t * info, unsigned zone, int64_t instant, bool twelve, char text[40]);
