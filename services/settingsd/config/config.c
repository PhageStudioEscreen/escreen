#include "config.h"
#include <string.h>

/* cJSON permits control characters, leading zeroes and malformed numbers,
 * and decodes U+0000 into a C string terminator. Check tokens before parsing.
 * Limit nesting even in unknown legacy fields on small embedded stacks. */
static bool tokens(const char * p, bool integers)
{
    int depth = 0;
    while(*p) {
        if(*p == '"') {
            for(p++; *p != '"'; p++) {
                if((unsigned char)*p < 32) return false;
                if(*p == '\\') {
                    if(!*++p) return false;
                    if(*p == 'u') {
                        if(strspn(p + 1, "0123456789ABCDEFabcdef") < 4 || !strncmp(p + 1, "0000", 4)) return false;
                        p += 4;
                    }
                }
            }
        } else if(*p == '-' || (*p >= '0' && *p <= '9')) {
            if(*p == '-') p++;
            size_t n = strspn(p, "0123456789");
            if(!n || (n > 1 && *p == '0')) return false;
            p += n;
            if(*p == '.') {
                if(integers) return false;
                n = strspn(++p, "0123456789");
                if(!n) return false;
                p += n;
            }
            if(*p == 'e' || *p == 'E') {
                if(integers) return false;
                p++;
                if(*p == '+' || *p == '-') p++;
                n = strspn(p, "0123456789");
                if(!n) return false;
                p += n;
            }
            if(*p && !strchr(" \n\t\r,]}", *p)) return false;
            continue;
        } else if(*p == '{' || *p == '[') {
            if(++depth > 32) return false;
        } else if(*p == '}' || *p == ']')
            depth--;
        else if((unsigned char)*p < 32 && !strchr("\n\t\r", *p))
            return false;
        p++;
    }
    return true;
}

static bool unique(const cJSON * root)
{
    const cJSON * item;
    cJSON_ArrayForEach(item, root)
    {
        if(item->string)
            for(const cJSON * other = item->next; other; other = other->next)
                if(!strcmp(item->string, other->string)) return false;
        if(!unique(item)) return false;
    }
    return true;
}

cJSON * config_json(const char * text)
{
    if(!text || !tokens(text, false)) return NULL;
    cJSON * obj = cJSON_ParseWithOpts(text, NULL, true);
    if(cJSON_IsObject(obj) && unique(obj)) return obj;
    cJSON_Delete(obj);
    return NULL;
}

bool config_number(const cJSON * item, uint32_t * out)
{
    if(!cJSON_IsNumber(item) || !(item->valuedouble >= 0 && item->valuedouble <= UINT32_MAX)) return false;
    *out = (uint32_t)item->valuedouble;
    return *out == item->valuedouble;
}

static bool read_field(const cJSON * item, int i, uint32_t * out)
{
    if(!pref_fields[i].boolean) return config_number(item, out);
    if(!cJSON_IsBool(item)) return false;
    *out = cJSON_IsTrue(item);
    return true;
}

static const char * group(int i)
{
    return i < PREF_VOLUME ? "display" : i < PREF_WARNING ? "sound" : "battery";
}

static const char * member(int i)
{
    return strchr(pref_fields[i].name, '.') + 1;
}

static file_status_t decode(const cJSON * root, bool factory, preferences_t * out)
{
    const cJSON *node, *field;
    unsigned seen   = 0;
    bool ok         = true;
    uint32_t schema = 0;
    cJSON_ArrayForEach(node, root)
    {
        if(!strcmp(node->string, "schema_version")) {
            if(config_number(node, &schema) && schema != PREF_SCHEMA) return UNSUPPORTED;
        } else if(!factory && !strcmp(node->string, "revision")) {
            if(!config_number(node, &out->revision)) ok = false;
        } else {
            if(strcmp(node->string, "display") && strcmp(node->string, "sound") && strcmp(node->string, "battery"))
                return UNSUPPORTED;
            if(!cJSON_IsObject(node)) {
                ok = false;
                continue;
            }
            cJSON_ArrayForEach(field, node)
            {
                int i;
                for(i = 0; i < PREF_COUNT; i++)
                    if(!strcmp(node->string, group(i)) && !strcmp(field->string, member(i))) break;
                if(i == PREF_COUNT) return UNSUPPORTED;
                if(!read_field(field, i, &out->value[i])) ok = false;
                seen |= PREF_BIT(i);
            }
        }
    }
    return ok && schema == PREF_SCHEMA && (factory || out->revision) && seen == PREF_ALL && pref_valid(out) ? VALID
                                                                                                            : DAMAGED;
}

file_status_t config_parse(const char * text, bool factory, preferences_t * out)
{
    cJSON * root = config_json(text);
    if(!root) return DAMAGED;
    preferences_t p      = {0};
    file_status_t status = decode(root, factory, &p);
    if(status == VALID && !tokens(text, true)) status = DAMAGED;
    if(status == VALID) *out = p;
    cJSON_Delete(root);
    return status;
}

bool config_import(const char * text, preferences_t * prefs)
{
    cJSON * root = config_json(text);
    if(!root) return false;
    preferences_t next = *prefs;
    bool pair          = true;
    for(int i = 0; i < PREF_COUNT; i++) {
        if(i == PREF_DIM_TIMEOUT || i == PREF_OFF_TIMEOUT) continue;
        const cJSON * section = cJSON_GetObjectItemCaseSensitive(root, group(i));
        const cJSON * field   = cJSON_GetObjectItemCaseSensitive(section, member(i));
        bool valid            = cJSON_IsObject(section) && read_field(field, i, &next.value[i]);
        if(i == PREF_BRIGHTNESS) {
            pair = valid;
            continue;
        }
        if(valid && (i != PREF_DIM || pair) && pref_valid(&next))
            *prefs = next;
        else
            next = *prefs;
    }
    cJSON_Delete(root);
    return true;
}

char * config_encode(const preferences_t * p)
{
    cJSON * root = cJSON_CreateObject();
    char * text  = NULL;
    if(!root || !cJSON_AddNumberToObject(root, "schema_version", PREF_SCHEMA) ||
       !cJSON_AddNumberToObject(root, "revision", p->revision))
        goto done;
    for(int i = 0; i < PREF_COUNT; i++) {
        cJSON * section = cJSON_GetObjectItemCaseSensitive(root, group(i));
        if(!section) section = cJSON_AddObjectToObject(root, group(i));
        if(!section || !(pref_fields[i].boolean ? cJSON_AddBoolToObject(section, member(i), p->value[i])
                                                : cJSON_AddNumberToObject(section, member(i), p->value[i])))
            goto done;
    }
    text = cJSON_PrintUnformatted(root);
done:
    cJSON_Delete(root);
    return text;
}
