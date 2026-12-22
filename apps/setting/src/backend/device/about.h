#pragma once
#include "backend/settings_backend.h"

typedef struct
{
    char model[128], label[48], soc[48], memory[32], kernel[96];
    storage_partition_t partitions[PARTITION_COUNT];
} platform_info_t;

void device_read_info(platform_info_t * info);
