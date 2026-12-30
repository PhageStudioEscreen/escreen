#include "preferences.h"
#include "pgs_paths.h"
#include <stdlib.h>

static quota_prefs_t current;

const quota_prefs_t * prefs_get(void)
{
    return &current;
}

static int number(const cJSON * obj, const char * key, int max, int fallback)
{
    const cJSON * v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if(!cJSON_IsNumber(v) || v->valueint != v->valuedouble || v->valueint < 0 || v->valueint > max ||
       (max >= 1440 && v->valueint % 30))
        return fallback;
    return v->valueint;
}

static bool valid(const quota_prefs_t * p)
{
    if((!p->days && !p->saturday) || (p->saturday && (p->days & 32)) || p->work[0] >= p->work[1]) return false;
    for(int i = 0; i < 2; i++)
        if(p->quiet[i] && p->from[i] == p->to[i]) return false;
    return true;
}

void prefs_load(void)
{
    char * raw  = pgs_read_config(pgs_paths());
    cJSON * obj = raw ? cJSON_ParseWithOpts(raw, NULL, true) : NULL;
    current     = (quota_prefs_t){.sound    = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(obj, "sound")),
                                  .recovery = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(obj, "recovery")),
                                  .days     = number(obj, "days", 127, 31),
                                  .saturday = number(obj, "saturday", 2, 0),
                                  .work     = {number(obj, "workStart", 1440, 540), number(obj, "workEnd", 1440, 1080)},
                                  .quiet    = {cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(obj, "quiet1")),
                                               cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(obj, "quiet2"))},
                                  .from = {number(obj, "from1", 1440, 720) % 1440, number(obj, "from2", 1440, 1320) % 1440},
                                  .to   = {number(obj, "to1", 1440, 840) % 1440, number(obj, "to2", 1440, 480) % 1440}};
    for(int i = 0; i < 2; i++)
        if(current.from[i] == current.to[i]) current.quiet[i] = false;
    if(!valid(&current)) {
        current.days     = 31;
        current.saturday = 0;
        current.work[0]  = 540;
        current.work[1]  = 1080;
    }
    cJSON_Delete(obj);
    free(raw);
}

bool prefs_save(const quota_prefs_t * p)
{
    if(!valid(p)) return false;
    const char * flag[] = {"false", "true"};
    char data[384];
    int n = snprintf(data, sizeof(data),
                     "{\"sound\":%s,\"recovery\":%s,\"days\":%d,\"saturday\":%d,\"workStart\":%d,\"workEnd\":%d,"
                     "\"quiet1\":%s,\"from1\":%d,\"to1\":%d,\"quiet2\":%s,\"from2\":%d,\"to2\":%d}\n",
                     flag[p->sound], flag[p->recovery], p->days, p->saturday, p->work[0], p->work[1], flag[p->quiet[0]],
                     p->from[0], p->to[0], flag[p->quiet[1]], p->from[1], p->to[1]);
    if(n <= 0 || (size_t)n >= sizeof(data) || !pgs_write_config(pgs_paths(), data)) return false;
    current = *p;
    return true;
}

bool prefs_quiet(const quota_prefs_t * p, time_t now)
{
    int minute = (int)(((long long)now + 8 * 3600) / 60 % 1440);
    for(int i = 0; i < 2; i++) {
        int a = p->from[i], b = p->to[i];
        if(p->quiet[i] && (a < b ? (minute >= a && minute < b) : (minute >= a || minute < b))) return true;
    }
    return false;
}

int prefs_saturday(time_t now)
{
    /* Monday 2024-01-01 00:00 Beijing time, same anchor as the collector. */
    long long weeks = ((long long)now - 1704038400) / 604800;
    return 1 + (int)(weeks & 1);
}
