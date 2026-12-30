#pragma once

#include "core/page.h"

enum { BT_ACTIVE, BT_SAVED, BT_NEARBY, BT_GROUPS };
/* IDs below BT_CAPACITY always refer to devices, never to row positions. */
enum { BT_POWER = BT_CAPACITY, BT_SETTINGS, BT_NAME, BT_DISCOVERABLE, BT_REFRESH, BT_MORE, BT_EMPTY };
enum { BT_LIST, BT_UNCOMMON_LIST, BT_DETAIL, BT_LOCAL, BT_EDIT_NAME };
enum { BT_PRIMARY, BT_AUDIO, BT_UNPAIR, BT_RECONNECT, BT_CONFIRM_FORGET };
enum { BT_VISIBLE_ROWS = 5, BT_UNCOMMON = 4 };

typedef struct
{
    int id, group;
} bt_row_t;

typedef struct
{
    const bt_backend_t * backend;
    bt_snapshot_t state;
    int page, detail_parent, focus, return_id, action;
    bool confirm, resumed, scan_on_ready, accept, follow_first;
    uint32_t forgotten_ms;
    char name_draft[BT_NAME_MAX + 1];
    bt_row_t rows[BT_CAPACITY + BT_GROUPS + 1];
    int count, top, uncommon, device_count;
} settings_bt_t;

static inline bool bt_is_list(const settings_bt_t * b)
{
    return b->page == BT_LIST || b->page == BT_UNCOMMON_LIST;
}

const char * bt_status_text(bt_status_t status);
void bt_rebuild(settings_bt_t * b);
bool bt_list_input(settings_bt_t * b, settings_key_t key);
bool bt_list_select(settings_bt_t * b, int index);
void bt_local_input(settings_bt_t * b, settings_key_t key);
void bt_detail_input(settings_bt_t * b, settings_key_t key);
bool bt_action_available(const settings_bt_t * b, int action);
int bt_default_action(const settings_bt_t * b);
bool bt_audio_selectable(const settings_bt_t * b);
void bt_audio_toggle(settings_bt_t * b);
int bt_output_id(const settings_bt_t * b);
bool bt_use_output(settings_bt_t * b, int id);
const char * bt_output_name(const settings_bt_t * b);
void bt_progress_input(settings_bt_t * b, settings_key_t key);
bool bt_poll(settings_bt_t * b, uint32_t elapsed_ms);
int bt_priority(bt_type_t type);
const char * bt_device_name(const bt_device_t * d);
const char * bt_device_icon(bt_type_t type);
const char * bt_type_name(bt_type_t type);
bool bt_save_name(settings_bt_t * b, const char * name);
