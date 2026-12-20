#include "core/mic_config.h"
#include "cJSON.h"

#include <string.h>

bool mic_filter_parse(mic_filter_t * filter, const char * json, const char * model)
{
    *filter = (mic_filter_t){0};
    if(!json) return false;
    cJSON * root = cJSON_ParseWithOpts(json, NULL, true);
    if(!root) return false;
    const cJSON * mic  = cJSON_GetObjectItemCaseSensitive(root, "microphone");
    const cJSON * list = cJSON_GetObjectItemCaseSensitive(mic, "excluded_inputs");
    if(!cJSON_IsObject(mic) || !cJSON_IsArray(list)) goto done;
    const cJSON * entry;
    cJSON_ArrayForEach(entry, list)
    {
        const cJSON * card   = cJSON_GetObjectItemCaseSensitive(entry, "card");
        const cJSON * device = cJSON_GetObjectItemCaseSensitive(entry, "device");
        const cJSON * target = cJSON_GetObjectItemCaseSensitive(entry, "model");
        if(!cJSON_IsObject(entry) || !cJSON_IsString(card) || !card->valuestring[0] ||
           strlen(card->valuestring) >= MIC_CARD_LENGTH)
            goto done;
        if(device && (!cJSON_IsNumber(device) || device->valueint < 0 || device->valueint > 255 ||
                      device->valuedouble != device->valueint))
            goto done;
        if(target) {
            if(!cJSON_IsString(target) || !target->valuestring[0]) goto done;
            if(model && *model && strcmp(model, target->valuestring)) continue;
        }
        if(filter->count >= MIC_EXCLUSIONS) goto done;
        mic_exclusion_t * rule = &filter->excluded[filter->count++];
        strcpy(rule->card, card->valuestring);
        rule->device = device ? device->valueint : -1;
    }
    filter->loaded = true;
done:
    cJSON_Delete(root);
    if(!filter->loaded) filter->count = 0;
    return filter->loaded;
}
