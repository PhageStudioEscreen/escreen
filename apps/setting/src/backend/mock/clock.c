#include "backend/clock_backend.h"
#include "backend/clock_info.h"
#include "pgs_paths.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/* Only private simulator state. No system bus, TZ environment or host clock. */
#define CLOCK_FILE "clock-sim.json"

static bool scenario(const char * key, const char * name)
{
    const char * value = getenv(key);
    return value && !strcmp(value, name);
}

static const char * read_clock(pgs_clock_snapshot_t * out)
{
    if(scenario("PGS_SIM_CLOCK", "offline")) return "Offline";
    if(scenario("PGS_SIM_CLOCK", "missing")) return "Unsupported";
    pgs_clock_snapshot_t snap = {.epoch    = "sim-clock",
                                 .timezone = "Asia/Shanghai",
                                 .hour_24  = true,
                                 .writable = !scenario("PGS_SIM_CLOCK", "readonly"),
                                 .applied  = !scenario("PGS_SIM_CLOCK", "unapplied")};
    errno                     = 0;
    char * text               = pgs_read_data(CLOCK_FILE);
    if(!text && errno != ENOENT) return "StorageError";
    if(text) {
        cJSON * root = cJSON_ParseWithOpts(text, NULL, true);
        free(text);
        const cJSON * zone     = cJSON_GetObjectItemCaseSensitive(root, "timezone");
        const cJSON * format   = cJSON_GetObjectItemCaseSensitive(root, "hour_24");
        const cJSON * revision = cJSON_GetObjectItemCaseSensitive(root, "revision");
        bool valid = cJSON_IsString(zone) && clock_zone_index(zone->valuestring) < ZONE_COUNT && cJSON_IsBool(format) &&
                     cJSON_IsNumber(revision) && revision->valuedouble >= 1 && revision->valuedouble <= UINT32_MAX &&
                     revision->valuedouble == (uint32_t)revision->valuedouble;
        if(valid) {
            strcpy(snap.timezone, zone->valuestring);
            snap.hour_24  = cJSON_IsTrue(format);
            snap.revision = (uint32_t)revision->valuedouble;
        }
        cJSON_Delete(root);
        if(!valid) return "StorageError";
    }
    *out = snap;
    return "OK";
}

static const char * save_clock(const pgs_clock_snapshot_t * base, const char * id, bool hour_24,
                               pgs_clock_snapshot_t * out)
{
    pgs_clock_snapshot_t current;
    const char * result = read_clock(&current);
    if(strcmp(result, "OK")) return result;
    if(!current.writable || current.revision == UINT32_MAX) return "ReadOnly";
    if(strcmp(base->epoch, current.epoch) || base->revision != current.revision) return "Conflict";
    if(clock_zone_index(id) >= ZONE_COUNT) return "ZoneUnavailable";
    const char * error = getenv("PGS_SIM_CLOCK_SAVE");
    if(error && !strcmp(error, "Unconfirmed")) return "CommitUncertain";
    if(error && *error && strcmp(error, "OK") && strcmp(error, "CommitUncertain")) return error;
    char buf[160];
    int n = snprintf(buf, sizeof(buf), "{\"revision\":%u,\"timezone\":\"%s\",\"hour_24\":%s}\n", current.revision + 1,
                     id, hour_24 ? "true" : "false");
    if(n <= 0 || (size_t)n >= sizeof(buf) || !pgs_write_data(CLOCK_FILE, buf, (size_t)n)) return "WriteFailed";
    if(error && !strcmp(error, "CommitUncertain")) return "CommitUncertain";
    return !strcmp(read_clock(out), "OK") ? "OK" : "CommitUncertain";
}

const clock_backend_t mock_clock_backend = {.read = read_clock, .save = save_clock};
