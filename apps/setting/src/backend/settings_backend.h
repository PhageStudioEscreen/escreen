#pragma once

#include "backend/display_config.h"
#include "backend/backup_backend.h"
#include "backend/ota_backend.h"
#include "backend/playback.h"
#include "backend/clock_info.h"
#include "backend/clock_backend.h"
#include "backend/proxy_backend.h"
#include "backend/usb_control.h"
#include "core/mic_config.h"
#include "backend/ipv4_config.h"
#include "backend/network_ping.h"
#include "backend/wifi_backend.h"
#include "backend/bluetooth_backend.h"
#include "backend/apps_backend.h"
#include "backend/keyboard_backend.h"

/* Stable logical keys, independent of the position of a card in the UI. */
typedef enum {
    KEY_NONE,
    KEY_USB_STATUS,
    KEY_USB_TETHERING,
    KEY_USB_MTP,
    KEY_USB_ADB,
    KEY_KEYBOARD_NAME,
    KEY_KEYBOARD_IDS,
    KEY_KEYBOARD_VERSION,
    KEY_KEYBOARD_BAUD,
    KEY_DISPLAY_BRIGHTNESS,
    KEY_DISPLAY_DIM, /* Idle delay preset, including "never". */
    KEY_DISPLAY_TIMEOUT,
    KEY_DISPLAY_DIM_LEVEL, /* Effective percentage of full brightness, updated with normal brightness. */
    KEY_SOUND_VOLUME,
    KEY_SOUND_MUTE,
    KEY_SOUND_KEYS,
    KEY_SOUND_SYSTEM,
    KEY_DEVICE_LABEL,
    KEY_BATTERY_LEVEL,    /* Percent, valid only when battery.level_reported. */
    KEY_BATTERY_CHARGING, /* battery_charge_t, independent of percent. */
    KEY_BATTERY_WARNING,
    KEY_BATTERY_SAVER,
    KEY_MORE_ABOUT,
    KEY_MORE_STORAGE,
    KEY_ABOUT_MODEL = KEY_MORE_STORAGE + 9, /* Preserve IDs after the two retired keyboard subpages. */
    KEY_ABOUT_PROCESSOR,
    KEY_ABOUT_MEMORY,
    KEY_ABOUT_KERNEL,
    KEY_LANGUAGE_LOCALE,
    KEY_LANGUAGE_AUTO_TIME,
    KEY_LANGUAGE_TIMEZONE,
    KEY_LANGUAGE_FORMAT,
    KEY_STORAGE_SYSTEM,
    /* Keep existing IDs across the retired free-space rows and update entry. */
    KEY_STORAGE_USER = KEY_STORAGE_SYSTEM + 2,
    KEY_SYSTEM_RESET = KEY_STORAGE_USER + 3,
    KEY_SYSTEM_LOADER,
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

typedef enum { FEEDBACK_NONE, FEEDBACK_KEY, FEEDBACK_SAVED, FEEDBACK_TEST, FEEDBACK_VOLUME } feedback_event_t;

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

typedef enum { CHARGE_UNKNOWN, CHARGE_IDLE, CHARGE_ACTIVE, CHARGE_FULL } battery_charge_t;
enum { BATTERY_WARNING_STEP = 10, BATTERY_WARNING_MAX = 3 }; /* 0 = off, 1..3 = 10..30% */
typedef struct
{
    bool level_reported; /* A valid 0% is different from a missing report. */
    uint16_t millivolts; /* Zero if unavailable. Internal batteries only. */
    bool temperature_reported;
    int16_t deci_celsius;
} battery_readings_t;

enum { PARTITION_SYSTEM, PARTITION_USER, PARTITION_COUNT };
typedef struct
{
    uint32_t used_mib, total_mib; /* Zero total means unavailable. */
} storage_partition_t;

typedef struct
{
    /* The asynchronous provider publishes independently refreshed groups. */
    bool info_watched, request_info, info_changed, display_changed, preferences_changed;
    usb_info_t usb_info;
    usb_control_t usb_control;
    bool usb_watched, usb_refresh;
    unsigned usb_session;
    clock_info_t clock;
    bool clock_watched;
    const char * display_notice;
    feedback_event_t feedback;
    bool feedback_failed;
    audio_inventory_t audio;
    input_command_t input_command;
    bool input_watched, input_failed;
    playback_status_t playback;
    bool playback_busy, request_playback;
    bool audio_watched, audio_changed, request_audio, audio_suspended;
    unsigned audio_session;
    bool keyboard_watched, request_keyboard, keyboard_changed;
    bool battery_watched, battery_visible, battery_changed;
    const char * battery_notice;
    keyboard_info_t keyboard_info;
    /* Optional device provider. values[] is its UI projection (including
     * drafts); the committed snapshot and outstanding patch stay private. */
    struct
    {
        void * context;
        const char * notice;
        bool available, writable[KEY_COUNT], busy, failed, dragging, can_reset, internal;
        mic_filter_t mic;
    } preferences;
    setting_value_t values[KEY_COUNT];
    battery_readings_t battery;
    storage_partition_t partitions[PARTITION_COUNT];
    mic_capture_t capture[MIC_LOCAL_CAPACITY];
    uint8_t mic_gain[MIC_SOURCE_COUNT];
    mic_processing_t mic_processing[MIC_LOCAL_CAPACITY];
    display_dim_ratio_t dim_ratio;
    usb_network_t usb_network;
    network_ping_t usb_ping;
} settings_data_t;

typedef enum { SYSTEM_IDLE, SYSTEM_PENDING, SYSTEM_DONE, SYSTEM_PREVIEW, SYSTEM_FAILED } system_result_t;

/* Callbacks run on the application thread. A successful write updates
 * the snapshot. Strings are borrowed until the next provider update. */
typedef struct
{
    void (*load)(settings_data_t * data);
    bool (*write)(settings_data_t * data, setting_id_t key, uint8_t value);
    /* Asynchronous providers stage a draft, never report it as committed.
     * flush schedules publication, poll delivers results on the UI thread. */
    bool (*stage)(settings_data_t * data, setting_id_t key, uint8_t value);
    void (*flush)(settings_data_t * data);
    void (*refresh)(settings_data_t * data);
    void (*close)(settings_data_t * data);
    bool (*prepare_action)(settings_data_t * data, setting_id_t action);
    /* Optional: publish device changes (e.g. battery) without blocking. */
    bool (*poll)(settings_data_t * data, uint32_t elapsed_ms);
    const clock_backend_t * clock;
    const proxy_backend_t * proxy;
    const backup_backend_t * backup;
    const ota_backend_t * ota;
    const wifi_backend_t * wifi;
    const bt_backend_t * bluetooth;
    /* A provider owns both the provisional state and the rollback clock.
     * Without this capability the observation page stays read-only. */
    void (*usb_command)(settings_data_t *, usb_command_t, const usb_profile_t *);
    /* Optional. Publish mode and static IPv4 together, or leave both unchanged. */
    bool (*save_usb_network)(settings_data_t * data, const usb_network_t * config);
    /* Optional, nonblocking. NULL cancels/invalidates. A new request supersedes
     * the old one. The config pointer is borrowed only for this call; poll
     * publishes completion even after the USB page has been closed. */
    void (*ping_usb)(settings_data_t * data, const usb_network_t * config);
    /* The target is the device being configured, not necessarily the active input. */
    bool (*write_mic)(settings_data_t * data, int id, setting_id_t control, uint8_t value);
    const apps_backend_t * apps;
    /* Optional: refresh the overview and detail from the same two filesystems. */
    void (*read_partitions)(storage_partition_t partitions[PARTITION_COUNT]);
    /* Optional, read-only. Never claim the UART or consume keyboard events. */
    void (*read_keyboard)(keyboard_info_t * info);
    /* Called only after confirmation. Start with *job == 0; a pending
     * operation is polled with its token, never started a second time. */
    system_result_t (*system_action)(settings_data_t * data, setting_id_t action, int * job);
} settings_backend_t;

static inline usb_profile_t usb_confirmed(const settings_data_t * d)
{
    return (usb_profile_t){.enabled = d->values[KEY_USB_ENABLED].number,
                           .adb     = d->values[KEY_USB_ADB].number,
                           .mtp     = d->values[KEY_USB_MTP].number,
                           .share   = d->values[KEY_USB_TETHERING].number,
                           .network = d->usb_network};
}

extern const settings_backend_t settings_default_backend;
