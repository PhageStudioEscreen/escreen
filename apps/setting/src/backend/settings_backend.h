#pragma once

#include "backend/ipv4_config.h"
#include "backend/network_ping.h"
#include "backend/wifi_backend.h"
#include "backend/bluetooth_backend.h"

/* Stable logical keys, independent of the position of a card in the UI. */
typedef enum {
    KEY_NONE,
    KEY_USB_STATUS,
    KEY_USB_TETHERING,
    KEY_USB_MTP,
    KEY_USB_ADB,
    KEY_KEYBOARD_OUTPUT,
    KEY_KEYBOARD_KEYS,
    KEY_KEYBOARD_LONG_PRESS,
    KEY_KEYBOARD_THEME,
    KEY_DISPLAY_BRIGHTNESS,
    KEY_DISPLAY_DIM,
    KEY_DISPLAY_TIMEOUT,
    KEY_DISPLAY_WAKE,
    KEY_SOUND_VOLUME,
    KEY_SOUND_MUTE,
    KEY_SOUND_KEYS,
    KEY_SOUND_SYSTEM,
    KEY_APPS_STARTUP,
    KEY_APPS_ORDER,
    KEY_DEVICE_LABEL,
    KEY_BATTERY_LEVEL,
    KEY_BATTERY_CHARGING,
    KEY_BATTERY_WARNING,
    KEY_BATTERY_SAVER,
    KEY_MORE_ABOUT,
    KEY_MORE_STORAGE,
    KEY_OUTPUT_CURRENT,
    KEY_OUTPUT_BLUETOOTH,
    KEY_OUTPUT_WIRELESS,
    KEY_OUTPUT_SCREEN,
    KEY_KEYS_LAYER,
    KEY_KEYS_CAPS_LOCK,
    KEY_KEYS_NUM_LOCK,
    KEY_KEYS_MACRO,
    KEY_VISIBILITY_HELLOWORLD,
    KEY_VISIBILITY_KEYBOARD,
    KEY_VISIBILITY_SETTINGS,
    KEY_VISIBILITY_MENU,
    KEY_APP_INFO_NAME,
    KEY_APP_INFO_VERSION,
    KEY_APP_INFO_SOURCE,
    KEY_APP_INFO_AUTHOR,
    KEY_ABOUT_MODEL,
    KEY_ABOUT_PROCESSOR,
    KEY_ABOUT_MEMORY,
    KEY_ABOUT_KERNEL,
    KEY_LANGUAGE_LOCALE,
    KEY_LANGUAGE_AUTO_TIME,
    KEY_LANGUAGE_TIMEZONE,
    KEY_LANGUAGE_FORMAT,
    KEY_STORAGE_SYSTEM,
    KEY_STORAGE_DATA,
    KEY_STORAGE_FREE,
    KEY_STORAGE_CACHE,
    KEY_SYSTEM_UPDATE,
    KEY_SYSTEM_RESET,
    KEY_SYSTEM_DIAGNOSTICS,
    KEY_SYSTEM_RESTART,
    KEY_USB_ENABLED, /* Master gate; child settings are retained while off. */
    KEY_COUNT
} setting_id_t;

typedef struct
{
    uint8_t number;
    const char * text;
} setting_value_t;

typedef enum { USB_RNDIS, USB_ECM } usb_mode_t;
typedef struct
{
    usb_mode_t mode;
    ipv4_values_t value; /* Screen address; the computer is the gateway. */
} usb_network_t;

typedef struct
{
    setting_value_t values[KEY_COUNT];
    usb_network_t usb_network;
    network_ping_t usb_ping;
} settings_data_t;

/* Callbacks run on the application thread. A successful write updates
 * the snapshot. Strings are borrowed until the next provider update. */
typedef struct
{
    void (*load)(settings_data_t * data);
    bool (*write)(settings_data_t * data, setting_id_t key, uint8_t value);
    /* Optional: publish device changes (e.g. battery) without blocking. */
    bool (*poll)(settings_data_t * data, uint32_t elapsed_ms);
    const wifi_backend_t * wifi;
    const bt_backend_t * bluetooth;
    /* Optional. Publish mode and static IPv4 together, or leave both unchanged. */
    bool (*save_usb_network)(settings_data_t * data, const usb_network_t * config);
    /* Optional, nonblocking. NULL cancels/invalidates. A new request supersedes
     * the old one. The config pointer is borrowed only for this call; poll
     * publishes completion even after the USB page has been closed. */
    void (*ping_usb)(settings_data_t * data, const usb_network_t * config);
} settings_backend_t;

extern const settings_backend_t settings_default_backend;
