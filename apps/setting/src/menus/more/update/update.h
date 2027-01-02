#pragma once
#include "core/page.h"
typedef struct
{
    ota_data_t data;
    uint32_t elapsed;
    bool confirm, proceed, installing, cleanup;
} settings_ota_t;
void ota_close(settings_model_t * m);
bool ota_busy(const ota_data_t * s);
