#pragma once

#include "backend/display_config.h"
#include "backend/ipv4_config.h"
#include "backend/network_ping.h"
#include "backend/wifi_backend.h"
#include "backend/bluetooth_backend.h"
#include "backend/apps_backend.h"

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
    KEY_DISPLAY_DIM, /* Idle delay preset, including "never". */
    KEY_DISPLAY_TIMEOUT,
    KEY_DISPLAY_DIM_LEVEL, /* Effective percentage of full brightness, updated with normal brightness. */
    KEY_SOUND_VOLUME,
    KEY_SOUND_MUTE,
    KEY_SOUND_KEYS,
    KEY_SOUND_SYSTEM,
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
    KEY_MIC_INPUT,
    KEY_MIC_MUTE,
    /* Per-input controls are written through write_mic, not global write. */
    KEY_MIC_GAIN,
    KEY_MIC_AUTO_GAIN,
    KEY_MIC_ECHO_CANCELLATION,
    KEY_MIC_NOISE_REDUCTION,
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

/* Capture slots are stable, independent of playback and ALSA card order.
 * Bluetooth uses its existing slots; a NULL card means a local slot is absent. */
enum {
    MIC_LOCAL_BASE     = BT_CAPACITY,
    MIC_LOCAL_CAPACITY = 8,
    MIC_SOURCE_COUNT   = MIC_LOCAL_BASE + MIC_LOCAL_CAPACITY,
    MIC_NONE           = UINT8_MAX
};
typedef struct
{
    const char * card;
    uint8_t device;
    const char * name;
    bool built_in; /* External capture cards are not board microphones. */
} mic_capture_t;

typedef struct
{
    bool aec, ans, agc;
} mic_processing_t;

typedef struct
{
    setting_value_t values[KEY_COUNT];
    mic_capture_t capture[MIC_LOCAL_CAPACITY];
    uint8_t mic_gain[MIC_SOURCE_COUNT];
    mic_processing_t mic_processing[MIC_LOCAL_CAPACITY];
    display_dim_ratio_t dim_ratio;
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
    /* The target is the device being configured, not necessarily the active input. */
    bool (*write_mic)(settings_data_t * data, int id, setting_id_t control, uint8_t value);
    const apps_backend_t * apps;
} settings_backend_t;

extern const settings_backend_t settings_default_backend;
