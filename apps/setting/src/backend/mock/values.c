#include "backend/mock/network_ping.h"
#include "backend/mock/storage.h"
#include "backend/mock/uart_hid.h"
#include "pgs_paths.h"

#include <stdlib.h>
#include <string.h>

extern const bt_backend_t mock_bluetooth_backend;
extern const wifi_backend_t mock_wifi_backend;
extern const apps_backend_t mock_apps_backend;

static const settings_data_t defaults = {.values = {
                                             [KEY_USB_ENABLED]           = {.number = 1},
                                             [KEY_USB_STATUS]            = {.text = "已连接"},
                                             [KEY_USB_TETHERING]         = {.number = 1},
                                             [KEY_USB_MTP]               = {.number = 0},
                                             [KEY_USB_ADB]               = {.number = 1},
                                             [KEY_DISPLAY_BRIGHTNESS]    = {.number = 65},
                                             [KEY_DISPLAY_DIM]           = {.number = 3},
                                             [KEY_DISPLAY_TIMEOUT]       = {.number = 1},
                                             [KEY_DISPLAY_DIM_LEVEL]     = {.number = 20},
                                             [KEY_SOUND_VOLUME]          = {.number = 45},
                                             [KEY_SOUND_MUTE]            = {.number = 0},
                                             [KEY_SOUND_KEYS]            = {.number = 0},
                                             [KEY_SOUND_SYSTEM]          = {.number = 1},
                                             [KEY_MIC_INPUT]             = {.number = MIC_NONE},
                                             [KEY_MIC_MUTE]              = {.number = 0},
                                             [KEY_DEVICE_LABEL]          = {.text = "ESCREEN  1.91\""},
                                             [KEY_BATTERY_LEVEL]         = {.number = 78},
                                             [KEY_BATTERY_CHARGING]      = {.number = CHARGE_ACTIVE},
                                             [KEY_BATTERY_WARNING]       = {.number = 2},
                                             [KEY_BATTERY_SAVER]         = {.number = 0},
                                             [KEY_MORE_ABOUT]            = {.text = "EScreen 191"},
                                             [KEY_ABOUT_MODEL]           = {.text = "EScreen 1.91\""},
                                             [KEY_ABOUT_PROCESSOR]       = {.text = "RK3506"},
                                             [KEY_ABOUT_MEMORY]          = {.text = "128 MB"},
                                             [KEY_ABOUT_KERNEL]          = {.text = "6.1.99"},
                                             [KEY_LANGUAGE_LOCALE]       = {.number = 0},
                                             [KEY_LANGUAGE_AUTO_TIME]    = {.number = 1},
                                             [KEY_LANGUAGE_TIMEZONE]     = {.number = 0},
                                             [KEY_LANGUAGE_FORMAT]       = {.number = 1},
                                             [KEY_SYSTEM_RESET]          = {.text = "仅设置项"},
                                             [KEY_SYSTEM_DIAGNOSTICS]    = {.text = "调试工具"},
                                             [KEY_SYSTEM_RESTART]        = {.text = "需确认"},
                                         }};

static bool level(const cJSON * value, int min, int max, int step)
{
    return cJSON_IsNumber(value) && value->valueint == value->valuedouble && value->valueint >= min &&
           value->valueint <= max && value->valueint % step == 0;
}

static bool setting_paths(const pgs_app_paths_t * paths)
{
    const char * id = strrchr(paths->dir, '/');
    return id && !strcmp(id + 1, "setting");
}

/* Initial preferences are not hardware policy. Opening settings never
 * saves over a file. In particular, userdata cannot opt in to a battery. */
static void load_preferences(settings_data_t * data)
{
    const pgs_app_paths_t * paths = pgs_paths();
    if(!setting_paths(paths)) return;
    char * text = pgs_read_config(paths);
    if(!text) text = read_text_file(paths->defaults);
    if(!text) return;
    cJSON * json = cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    if(!json) return;
    const cJSON * battery = cJSON_GetObjectItemCaseSensitive(json, "battery");
    const cJSON * warning = cJSON_GetObjectItemCaseSensitive(battery, "warning_percent");
    const cJSON * saver   = cJSON_GetObjectItemCaseSensitive(battery, "saver");
    if(level(warning, 0, BATTERY_WARNING_MAX * BATTERY_WARNING_STEP, BATTERY_WARNING_STEP))
        data->values[KEY_BATTERY_WARNING].number = warning->valueint / BATTERY_WARNING_STEP;
    if(cJSON_IsBool(saver)) data->values[KEY_BATTERY_SAVER].number = cJSON_IsTrue(saver);
    const cJSON * display = cJSON_GetObjectItemCaseSensitive(json, "display");
    const cJSON * screen  = cJSON_GetObjectItemCaseSensitive(display, "brightness");
    const cJSON * dim     = cJSON_GetObjectItemCaseSensitive(display, "dim_brightness");
    if(level(screen, 5, 100, 5) && level(dim, 1, display_dim_limit(screen->valueint), 1)) {
        data->values[KEY_DISPLAY_BRIGHTNESS].number = screen->valueint;
        data->values[KEY_DISPLAY_DIM_LEVEL].number  = dim->valueint;
    }
    const cJSON * sound  = cJSON_GetObjectItemCaseSensitive(json, "sound");
    const cJSON * volume = cJSON_GetObjectItemCaseSensitive(sound, "volume");
    if(level(volume, 0, 100, 5)) data->values[KEY_SOUND_VOLUME].number = volume->valueint;
    const char * names[]      = {"muted", "key_tones", "prompt_tones"};
    const setting_id_t keys[] = {KEY_SOUND_MUTE, KEY_SOUND_KEYS, KEY_SOUND_SYSTEM};
    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const cJSON * value = cJSON_GetObjectItemCaseSensitive(sound, names[i]);
        if(cJSON_IsBool(value)) data->values[keys[i]].number = cJSON_IsTrue(value);
    }
    cJSON_Delete(json);
}

/* Modify just the selected preference. Old installations have no battery
 * object and clearing settings must not be undone by a stale snapshot. */
static bool save_battery(setting_id_t key, uint8_t value)
{
    bool warning = key == KEY_BATTERY_WARNING;
    if(value > (warning ? BATTERY_WARNING_MAX : 1)) return false;
    const pgs_app_paths_t * paths = pgs_paths();
    if(!setting_paths(paths)) return false;
    char * text = pgs_read_config(paths);
    if(!text) return false;
    cJSON * root = cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    bool saved = false;
    if(cJSON_IsObject(root)) {
        cJSON * battery = cJSON_GetObjectItemCaseSensitive(root, "battery");
        if(!battery) battery = cJSON_AddObjectToObject(root, "battery");
        if(cJSON_IsObject(battery)) {
            const char * name = warning ? "warning_percent" : "saver";
            cJSON_DeleteItemFromObjectCaseSensitive(battery, name);
            cJSON * item   = warning ? cJSON_AddNumberToObject(battery, name, value * BATTERY_WARNING_STEP)
                                     : cJSON_AddBoolToObject(battery, name, value);
            char * updated = item ? cJSON_PrintUnformatted(root) : NULL;
            if(updated && strlen(updated) <= 65536) saved = pgs_write_config(paths, updated);
            cJSON_free(updated);
        }
    }
    cJSON_Delete(root);
    return saved;
}

static void load_battery(settings_data_t * data)
{
    data->battery = (battery_readings_t){
        .level_reported = true, .millivolts = 4012, .temperature_reported = true, .deci_celsius = 286};
#if defined(PC_SIM) && PC_SIM
    const char * level_text = getenv("PGS_SIM_BATTERY_LEVEL");
    if(level_text) {
        size_t digits                = strspn(level_text, "0123456789");
        int value                    = digits && digits <= 3 && !level_text[digits] ? atoi(level_text) : -1;
        data->battery.level_reported = value >= 0 && value <= 100;
        if(data->battery.level_reported) data->values[KEY_BATTERY_LEVEL].number = value;
    }
    const char * status = getenv("PGS_SIM_BATTERY_STATUS");
    if(status)
        data->values[KEY_BATTERY_CHARGING].number = !strcmp(status, "charging") ? CHARGE_ACTIVE
                                                    : !strcmp(status, "idle")   ? CHARGE_IDLE
                                                    : !strcmp(status, "full")   ? CHARGE_FULL
                                                                                : CHARGE_UNKNOWN;
#endif
}

static void load(settings_data_t * data)
{
    *data = defaults;
    load_battery(data);
    load_preferences(data);
    /* An enumerated PCM is not proof of working hardware. Keep both raw
     * endpoints so the 191 exclusions are also exercised in the simulator. */
    data->capture[0] = (mic_capture_t){"rockchip-es8311", 0, "扬声器回环", false};
    data->capture[1] = (mic_capture_t){"rk3506-acodec-mic", 0, "内置麦克风", true};
    for(int i = 0; i < MIC_SOURCE_COUNT; i++) data->mic_gain[i] = 60;
    for(int i = 0; i < MIC_LOCAL_CAPACITY; i++) data->mic_processing[i] = (mic_processing_t){.aec = true, .ans = true};
    data->dim_ratio = (display_dim_ratio_t){.screen = data->values[KEY_DISPLAY_BRIGHTNESS].number,
                                            .dim    = data->values[KEY_DISPLAY_DIM_LEVEL].number};
    /* Windows ICS example: the computer's USB adapter is 192.168.137.1. */
    data->usb_network = (usb_network_t){
        .mode  = USB_RNDIS,
        .value = {[IP_ADDRESS] = "192.168.137.100",
                  [IP_ROUTER]  = "192.168.137.1",
                  [IP_MASK]    = "255.255.255.0",
                  [IP_DNS]     = "192.168.137.1"},
    };
}

static bool write_value(settings_data_t * data, setting_id_t key, uint8_t value)
{
    if(key >= KEY_KEYBOARD_NAME && key <= KEY_KEYBOARD_BAUD) return false;
    if(key >= KEY_MIC_GAIN && key <= KEY_MIC_NOISE_REDUCTION) return false;
    if(key == KEY_BATTERY_LEVEL || key == KEY_BATTERY_CHARGING) return false;
    if((key == KEY_BATTERY_WARNING || key == KEY_BATTERY_SAVER) && !save_battery(key, value)) return false;
    /* Publish the two related levels together, not as two fallible writes. */
    if(key == KEY_DISPLAY_BRIGHTNESS)
        data->values[KEY_DISPLAY_DIM_LEVEL].number = display_scaled_dim(value, data->dim_ratio);
    else if(key == KEY_DISPLAY_DIM_LEVEL) {
        unsigned brightness = data->values[KEY_DISPLAY_BRIGHTNESS].number;
        if(!value || value > display_dim_limit(brightness)) return false;
        data->dim_ratio = (display_dim_ratio_t){.screen = brightness, .dim = value};
    }
    data->values[key].number = value;
    return true;
}

static bool write_mic(settings_data_t * data, int id, setting_id_t control, uint8_t value)
{
    if(id < 0 || id >= MIC_SOURCE_COUNT) return false;
    int slot = id - MIC_LOCAL_BASE;
    if(slot >= 0 && !data->capture[slot].card) return false;
    mic_processing_t * processing = slot >= 0 && data->capture[slot].built_in ? &data->mic_processing[slot] : NULL;
    if(control == KEY_MIC_GAIN) {
        if(value > 100 || (processing && processing->agc)) return false;
        data->mic_gain[id] = value;
        return true;
    }
    if(!processing || value > 1) return false;
    switch(control) {
        case KEY_MIC_ECHO_CANCELLATION: processing->aec = value; break;
        case KEY_MIC_NOISE_REDUCTION: processing->ans = value; break;
        case KEY_MIC_AUTO_GAIN: processing->agc = value; break;
        default: return false;
    }
    return true;
}

static bool save_usb_network(settings_data_t * data, const usb_network_t * config)
{
    data->usb_network = *config;
    return true;
}

const settings_backend_t settings_default_backend = {
    .apps             = &mock_apps_backend,
    .load             = load,
    .write            = write_value,
    .wifi             = &mock_wifi_backend,
    .bluetooth        = &mock_bluetooth_backend,
    .save_usb_network = save_usb_network,
    .ping_usb         = mock_ping_usb,
    .write_mic        = write_mic,
    .read_partitions  = mock_read_partitions,
    .read_keyboard    = mock_read_keyboard,
    .poll             = mock_poll_usb_ping,
};
