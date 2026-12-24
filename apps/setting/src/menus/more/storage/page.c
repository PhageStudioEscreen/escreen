#include "settings_model.h"
#include "storage.h"
#include "system/option.h"
#include "user/option.h"

#include <stdio.h>

int storage_usage_percent(const storage_partition_t * partition)
{
    uint32_t total = partition->total_mib;
    if(!total || partition->used_mib > total) return -1;
    return (int)((partition->used_mib * 100ULL + total / 2) / total);
}

void storage_capacity_text(char text[16], uint32_t mib)
{
    if(mib < 1024) {
        snprintf(text, 16, "%u MiB", mib);
        return;
    }
    unsigned unit   = mib < 1024 * 1024 ? 1024 : 1024 * 1024;
    unsigned tenths = (10ULL * mib + unit / 2) / unit;
    snprintf(text, 16, "%u.%u %s", tenths / 10, tenths % 10, unit == 1024 ? "GiB" : "TiB");
}

const settings_page_def_t more_storage_page = {
    .title     = "存储空间",
    .list_rows = PARTITION_COUNT,
    .items     = {[PARTITION_SYSTEM] = &system_option, [PARTITION_USER] = &user_option},
};
