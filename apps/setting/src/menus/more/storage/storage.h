#pragma once

#include "backend/settings_backend.h"

/* A missing or inconsistent snapshot has no meaningful usage percentage. */
int storage_usage_percent(const storage_partition_t * partition);
void storage_capacity_text(char text[16], uint32_t mib);
