#pragma once

#include "core/page.h"
#include "menus/more/update/update.h"
#include "menus/more/backup/backup.h"
#include "menus/more/language/clock.h"
#include "menus/more/proxy/proxy.h"
#include "core/mic_config.h"
#include "menus/wlan/wlan.h"
#include "menus/bluetooth/bluetooth.h"
#include "menus/usb/usb.h"
#include "menus/keyboard/keyboard.h"
#include "menus/more/system/system.h"
#include "menus/sound/sound.h"
#include "menus/microphone/microphone.h"
#include "menus/battery/battery.h"
#include "menus/apps/apps.h"

struct settings_model
{
    const settings_backend_t * backend;
    settings_data_t data;
    settings_page_t page;
    int home, tile, parent_tile;
    bool editing, write_failed;
    setting_id_t edit_key;
    uint8_t draft;
    settings_wifi_t wifi;
    settings_bt_t bt;
    settings_usb_t usb;
    settings_keyboard_t keyboard;
    settings_system_t system;
    settings_audio_t sound, microphone;
    clock_page_t clock;
    settings_proxy_t proxy;
    settings_backup_t backup;
    settings_ota_t ota;
    mic_filter_t mic_filter;
    bool battery_internal;
    settings_apps_t apps;
};

void settings_init(settings_model_t * m);
bool settings_can_edit(const settings_model_t * m, setting_id_t key);
bool settings_change(settings_model_t * m, setting_id_t key, uint8_t value);
void settings_flush(settings_model_t * m);
void settings_refresh(settings_model_t * m);
void settings_init_with_backend(settings_model_t * m, const settings_backend_t * backend);
/* False requests the app's standard BACK / MENU overlay. */
bool settings_input(settings_model_t * m, settings_key_t key);
bool settings_tick(settings_model_t * m, uint32_t elapsed_ms);
bool settings_select(settings_model_t * m, int index);

settings_item_t settings_item(const settings_model_t * m, int index);
uint8_t settings_number(const settings_model_t * m, setting_id_t key);
const char * settings_text(const settings_model_t * m, setting_id_t key);
const char * settings_choice(const settings_model_t * m, settings_page_t page, setting_id_t key);
const char * settings_percent(unsigned value, char scratch[16]);
const char * settings_value(const settings_model_t * m, int index, char scratch[16]);
const char * settings_summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE]);
void settings_readonly(settings_item_t * item, const char * text);
