#pragma once

#include "core/network_form.h"

/* Row slots 1..count and count+1 (refresh) must never alias the gear. */
enum { WIFI_SETTINGS = WIFI_CAPACITY + 2 };
typedef struct
{
    bool open, picking;
    int item, choice;
} wifi_local_t;

enum { WIFI_CURRENT, WIFI_SAVED, WIFI_NEARBY, WIFI_GROUPS };
enum { WIFI_CONNECT, WIFI_AUTO, WIFI_FORGET, WIFI_IP };
enum { WIFI_PASSWORD_MIN = 8, WIFI_PASSWORD_MAX = 63 };

enum { IP_MODE = IP_FIELDS, IP_SAVE };
typedef struct
{
    bool open, editing;
    int focus, confirm;
    const char * error;
    wifi_ip_config_t draft;
} wifi_ip_editor_t;

typedef struct
{
    const wifi_backend_t * backend;
    wifi_snapshot_t state;
    int ids[WIFI_CAPACITY], count, group_size[WIFI_GROUPS];
    int cursor, return_id, action;
    bool details, confirm, password, scan_on_ready;
    wifi_ip_editor_t editor;
    wifi_local_t local;
} settings_wifi_t;

const char * wifi_status_text(const wifi_snapshot_t * state);
void settings_wifi_init(settings_wifi_t * w, const wifi_backend_t * backend);
bool settings_wifi_select(settings_wifi_t * w, int index);
bool settings_wifi_input(settings_wifi_t * w, settings_key_t key);
bool settings_wifi_tick(settings_wifi_t * w, uint32_t elapsed_ms);
bool settings_wifi_submit_password(settings_wifi_t * w, const char * password);
bool settings_wifi_submit_ip(settings_wifi_t * w, const char * text);
bool wifi_ip_dirty(const settings_wifi_t * w);
const char * settings_wifi_ip(const settings_network_t * net, const wifi_ip_config_t * config, int field);
