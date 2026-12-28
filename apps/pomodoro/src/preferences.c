#include "preferences.h"
#include "pgs_paths.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

int today(void)
{
    time_t now = time(NULL);
    struct tm date;
    if(!localtime_r(&now, &date)) return 0;
    return (date.tm_year + 1900) * 10000 + (date.tm_mon + 1) * 100 + date.tm_mday;
}

static int read_int(const cJSON * json, const char * key, int maximum, int fallback)
{
    const cJSON * item = cJSON_GetObjectItemCaseSensitive(json, key);
    if(!cJSON_IsNumber(item) || item->valueint < 1 || item->valueint > maximum || item->valuedouble != item->valueint)
        return fallback;
    return item->valueint;
}

void load_preferences(pomodoro_t * timer)
{
    const char * keys[PHASES] = {"focus", "short", "long"};
    timer->prefs              = (preferences_t){.minutes = {25, 5, 15}, .bell = true};
    char * text               = pgs_read_config(pgs_paths());
    cJSON * json              = text ? cJSON_ParseWithOpts(text, NULL, true) : NULL;
    for(int i = 0; i < PHASES; i++) {
        timer->prefs.minutes[i] = read_int(json, keys[i], MAX_MINUTES, timer->prefs.minutes[i]);
    }
    timer->prefs.rounds = read_int(json, "rounds", MAX_ROUNDS, DEFAULT_ROUNDS);
    const cJSON * bell  = cJSON_GetObjectItemCaseSensitive(json, "bell");
    if(cJSON_IsBool(bell)) timer->prefs.bell = cJSON_IsTrue(bell);
    const cJSON * tone = cJSON_GetObjectItemCaseSensitive(json, "tone");
    if(cJSON_IsString(tone) && strlen(tone->valuestring) < sizeof(timer->prefs.tone))
        strcpy(timer->prefs.tone, tone->valuestring);
    cJSON_Delete(json);
    free(text);

    pomodoro_day(timer, today());
    text = pgs_read_data("today");
    int day, count;
    if(text && sscanf(text, "%8d %4d", &day, &count) == 2 && day == timer->day && count >= 0 && count <= 1440)
        timer->completed = count;
    free(text);
}

bool save_preferences(const preferences_t * prefs)
{
    cJSON * json = cJSON_CreateObject();
    bool built   = json && cJSON_AddNumberToObject(json, "focus", prefs->minutes[FOCUS]) &&
                 cJSON_AddNumberToObject(json, "short", prefs->minutes[SHORT_BREAK]) &&
                 cJSON_AddNumberToObject(json, "long", prefs->minutes[LONG_BREAK]) &&
                 cJSON_AddNumberToObject(json, "rounds", prefs->rounds) &&
                 cJSON_AddBoolToObject(json, "bell", prefs->bell) && cJSON_AddStringToObject(json, "tone", prefs->tone);
    char * text = built ? cJSON_PrintUnformatted(json) : NULL;
    bool ok     = text && pgs_write_config(pgs_paths(), text);
    cJSON_free(text);
    cJSON_Delete(json);
    return ok;
}

bool save_count(const pomodoro_t * timer)
{
    char text[32];
    int size = snprintf(text, sizeof(text), "%d %d\n", timer->day, timer->completed);
    return pgs_write_data("today", text, size);
}
