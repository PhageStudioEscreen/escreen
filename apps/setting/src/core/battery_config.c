#include "core/battery_config.h"
#include "cJSON.h"

#include <string.h>

/* cJSON returns the first matching member even when the file is ambiguous. */
static bool repeated(const cJSON * member)
{
    if(!member) return false;
    for(const cJSON * p = member->next; p; p = p->next)
        if(!strcmp(p->string, member->string)) return true;
    return false;
}

bool battery_internal_config(const char * json, const char * model)
{
    if(!json) return false;
    cJSON * root          = cJSON_ParseWithOpts(json, NULL, true);
    const cJSON * battery = cJSON_GetObjectItemCaseSensitive(root, "battery");
    const cJSON * type    = cJSON_GetObjectItemCaseSensitive(battery, "type");
    const cJSON * models  = cJSON_GetObjectItemCaseSensitive(battery, "models");
    bool enabled          = cJSON_IsObject(battery) && cJSON_IsString(type) && !strcmp(type->valuestring, "internal") &&
                   !repeated(battery) && !repeated(type) && !repeated(models);
    /* A single package can be used on several boards. An optional list
     * narrows the opt-in; a malformed list must never widen it. */
    if(enabled && models) {
        enabled = false;
        if(cJSON_IsArray(models) && model && *model) {
            const cJSON * entry;
            cJSON_ArrayForEach(entry, models)
            {
                if(!cJSON_IsString(entry) || !*entry->valuestring) {
                    enabled = false;
                    break;
                }
                if(!strcmp(entry->valuestring, model)) enabled = true;
            }
        }
    }
    cJSON_Delete(root);
    return enabled;
}
