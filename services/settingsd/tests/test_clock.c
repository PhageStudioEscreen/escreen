#include "pgs_clock.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    pgs_clock_snapshot_t initial, updated;
    assert(!strcmp(pgs_clock_read(&initial), "OK"));
    assert(!strcmp(initial.timezone, "Asia/Shanghai") && initial.hour_24 && initial.writable && initial.applied);
    assert(!initial.revision);
    assert(!strcmp(pgs_clock_save(&initial, "../../invalid", false, &updated), "InvalidChange"));
    assert(!strcmp(pgs_clock_save(&initial, "Asia/Tokyo", false, &updated), "OK"));
    assert(!strcmp(updated.timezone, "Asia/Tokyo") && !updated.hour_24 && updated.revision == 1 && updated.applied);
    assert(!strcmp(pgs_clock_save(&initial, "Etc/UTC", true, &initial), "Conflict"));
    assert(!strcmp(pgs_clock_save(&updated, "Asia/Tokyo", false, &updated), "OK"));
    assert(updated.revision == 1 && updated.applied);
    return 0;
}
