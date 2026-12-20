#include "backend/mock/network_ping.h"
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
                                             [KEY_KEYBOARD_OUTPUT]       = {.text = "USB"},
                                             [KEY_KEYBOARD_KEYS]         = {.text = "第 0 层"},
                                             [KEY_KEYBOARD_LONG_PRESS]   = {.number = 0},
                                             [KEY_KEYBOARD_THEME]        = {.number = 0},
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
                                             [KEY_BATTERY_LEVEL]         = {.text = "78%"},
                                             [KEY_BATTERY_CHARGING]      = {.text = "充电中"},
                                             [KEY_BATTERY_WARNING]       = {.number = 1},
                                             [KEY_BATTERY_SAVER]         = {.number = 0},
                                             [KEY_MORE_ABOUT]            = {.text = "EScreen 191"},
                                             [KEY_MORE_STORAGE]          = {.text = "可用 2 GB"},
                                             [KEY_OUTPUT_CURRENT]        = {.text = "USB"},
                                             [KEY_OUTPUT_BLUETOOTH]      = {.text = "BLE 1 - 3"},
                                             [KEY_OUTPUT_WIRELESS]       = {.text = "未连接"},
                                             [KEY_OUTPUT_SCREEN]         = {.text = "UART-HID"},
                                             [KEY_KEYS_LAYER]            = {.text = "0"},
                                             [KEY_KEYS_CAPS_LOCK]        = {.text = "关闭"},
                                             [KEY_KEYS_NUM_LOCK]         = {.text = "开启"},
                                             [KEY_KEYS_MACRO]            = {.text = "空闲"},
                                             [KEY_ABOUT_MODEL]           = {.text = "EScreen 1.91\""},
                                             [KEY_ABOUT_PROCESSOR]       = {.text = "RK3506"},
                                             [KEY_ABOUT_MEMORY]          = {.text = "128 MB"},
                                             [KEY_ABOUT_KERNEL]          = {.text = "6.1.99"},
                                             [KEY_LANGUAGE_LOCALE]       = {.number = 0},
                                             [KEY_LANGUAGE_AUTO_TIME]    = {.number = 1},
                                             [KEY_LANGUAGE_TIMEZONE]     = {.number = 0},
                                             [KEY_LANGUAGE_FORMAT]       = {.number = 1},
                                             [KEY_STORAGE_SYSTEM]        = {.text = "1.4 GB"},
                                             [KEY_STORAGE_DATA]          = {.text = "996 MB"},
                                             [KEY_STORAGE_FREE]          = {.text = "2.1 GB"},
                                             [KEY_STORAGE_CACHE]         = {.text = "2.0 GB"},
                                             [KEY_SYSTEM_UPDATE]         = {.text = "检查更新"},
                                             [KEY_SYSTEM_RESET]          = {.text = "仅设置项"},
                                             [KEY_SYSTEM_DIAGNOSTICS]    = {.text = "调试工具"},
                                             [KEY_SYSTEM_RESTART]        = {.text = "需确认"},
                                         }};

static bool level(const cJSON * value, int min, int max, int step)
{
    return cJSON_IsNumber(value) && value->valueint == value->valuedouble && value->valueint >= min &&
           value->valueint <= max && value->valueint % step == 0;
}

/* Initial preferences are not hardware policy. The rest of this provider
 * still simulates live adjustments; opening settings never saves over a file. */
static void load_preferences(settings_data_t * data)
{
    const pgs_app_paths_t * paths = pgs_paths();
    const char * id               = strrchr(paths->dir, '/');
    if(!id || strcmp(id + 1, "setting")) return;
    char * text = pgs_read_config(paths);
    if(!text) text = read_text_file(paths->defaults);
    if(!text) return;
    cJSON * json = cJSON_ParseWithOpts(text, NULL, true);
    free(text);
    if(!json) return;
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

static void load(settings_data_t * data)
{
    *data = defaults;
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
    if(key >= KEY_MIC_GAIN && key <= KEY_MIC_NOISE_REDUCTION) return false;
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
    .poll             = mock_poll_usb_ping,
};
