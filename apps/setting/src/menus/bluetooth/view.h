#pragma once

#include "ui/radio.h"

void bt_scan_create(lv_obj_t * root);
void bt_scan_reset(void);
void bt_scan_show(void);
void bt_power_show(void);
void bt_discovery_show(void);
void bt_local_show(void);
void bt_name_button(void);
void bt_name_show(void);
void bt_name_error(void);
void bt_list_show(void);
void bt_uncommon_show(void);
void bt_list_scrollbar(void);
void bt_device_row(lv_obj_t * group, int row, int id);
void bt_detail_show(void);
void bt_audio_button(lv_obj_t * button);
void bt_connect_button(lv_obj_t * btn, const bt_device_t * d, bool selected);
void bt_forget_confirm(const bt_device_t * d);
void bt_forget_button(lv_obj_t * btn, bool selected, bool confirm);
void bt_decision(const char * yes, int choice);
void bt_progress_show(void);
bool bt_progress_key(settings_key_t key);
bool bt_progress_update(void);
