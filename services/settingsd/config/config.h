#pragma once
#include "pgs_preferences.h"
#include "cJSON.h"

typedef enum { VALID, MISSING, DAMAGED, UNSUPPORTED, INACCESSIBLE } file_status_t;

cJSON * config_json(const char * text);
file_status_t config_parse(const char * text, bool factory, preferences_t * out);
bool config_import(const char * text, preferences_t * prefs);
char * config_encode(const preferences_t * prefs);
bool config_number(const cJSON * item, uint32_t * out);
