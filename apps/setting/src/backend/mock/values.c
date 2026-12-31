#include "backend/mock/network_ping.h"
#include "backend/mock/usb.h"
#include "menus/audio/feedback/feedback.h"
#include "menus/microphone/microphone.h"
#include "backend/common/storage.h"
#include "backend/common/packages.h"
#include "backend/common/uart_hid.h"
#include "backend/common/system.h"
#include "pgs_paths.h"

#include <stdlib.h>
#include <string.h>

extern const bt_backend_t mock_bluetooth_backend;
extern const wifi_backend_t mock_wifi_backend;

static const settings_data_t defaults = {.values = {
                                             [KEY_USB_ENABLED]        = {.number = 1},
                                             [KEY_USB_STATUS]         = {.text = "已连接"},
                                             [KEY_USB_TETHERING]      = {.number = 1},
                                             [KEY_USB_MTP]            = {.number = 0},
                                             [KEY_USB_ADB]            = {.number = 1},
                                             [KEY_DISPLAY_BRIGHTNESS] = {.number = 65},
                                             [KEY_DISPLAY_DIM]        = {.number = 3},
                                             [KEY_DISPLAY_TIMEOUT]    = {.number = 1},
                                             [KEY_DISPLAY_DIM_LEVEL]  = {.number = 20},
                                             [KEY_SOUND_VOLUME]       = {.number = 45},
                                             [KEY_SOUND_MUTE]         = {.number = 0},
                                             [KEY_SOUND_KEYS]         = {.number = 0},
                                             [KEY_SOUND_SYSTEM]       = {.number = 1},
                                             [KEY_MIC_INPUT]          = {.number = MIC_NONE},
                                             [KEY_MIC_MUTE]           = {.number = 0},
                                             [KEY_DEVICE_LABEL]       = {.text = "ESCREEN  1.91\""},
                                             [KEY_BATTERY_WARNING]    = {.number = 2},
                                             [KEY_BATTERY_SAVER]      = {.number = 0},
                                             [KEY_MORE_ABOUT]         = {.text = "EScreen 191"},
                                             [KEY_ABOUT_MODEL]        = {.text = "EScreen 1.91\""},
                                             [KEY_ABOUT_PROCESSOR]    = {.text = "RK3506"},
                                             [KEY_ABOUT_MEMORY]       = {.text = "128 MB"},
                                             [KEY_ABOUT_KERNEL]       = {.text = "6.1.99"},
                                             [KEY_LANGUAGE_LOCALE]    = {.number = 0},
                                             [KEY_LANGUAGE_AUTO_TIME] = {.number = 1},
                                             [KEY_LANGUAGE_TIMEZONE]  = {.number = 0},
                                             [KEY_LANGUAGE_FORMAT]    = {.number = 1},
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

/* A partial user profile can still supply individual preferences. A factory
 * reset, however, must not replace that profile with an incomplete template. */
static bool apply_preferences(settings_data_t * data, const cJSON * json)
{
    if(!cJSON_IsObject(json)) return false;
    bool complete         = true;
    const cJSON * battery = cJSON_GetObjectItemCaseSensitive(json, "battery");
    const cJSON * warning = cJSON_GetObjectItemCaseSensitive(battery, "warning_percent");
    const cJSON * saver   = cJSON_GetObjectItemCaseSensitive(battery, "saver");
    bool valid_warning    = level(warning, 0, BATTERY_WARNING_MAX * BATTERY_WARNING_STEP, BATTERY_WARNING_STEP);
    /* Older packages predate the battery section. */
    if(battery && (!valid_warning || !cJSON_IsBool(saver))) complete = false;
    if(valid_warning) data->values[KEY_BATTERY_WARNING].number = warning->valueint / BATTERY_WARNING_STEP;
    if(cJSON_IsBool(saver)) data->values[KEY_BATTERY_SAVER].number = cJSON_IsTrue(saver);
    const cJSON * display = cJSON_GetObjectItemCaseSensitive(json, "display");
    const cJSON * screen  = cJSON_GetObjectItemCaseSensitive(display, "brightness");
    const cJSON * dim     = cJSON_GetObjectItemCaseSensitive(display, "dim_brightness");
    if(level(screen, 5, 100, 5) && level(dim, 1, display_dim_limit(screen->valueint), 1)) {
        data->values[KEY_DISPLAY_BRIGHTNESS].number = screen->valueint;
        data->values[KEY_DISPLAY_DIM_LEVEL].number  = dim->valueint;
    } else
        complete = false;
    const cJSON * sound  = cJSON_GetObjectItemCaseSensitive(json, "sound");
    const cJSON * volume = cJSON_GetObjectItemCaseSensitive(sound, "volume");
    if(level(volume, 0, 100, 5))
        data->values[KEY_SOUND_VOLUME].number = volume->valueint;
    else
        complete = false;
    const char * names[]      = {"muted", "key_tones", "prompt_tones"};
    const setting_id_t keys[] = {KEY_SOUND_MUTE, KEY_SOUND_KEYS, KEY_SOUND_SYSTEM};
    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        const cJSON * value = cJSON_GetObjectItemCaseSensitive(sound, names[i]);
        if(cJSON_IsBool(value))
            data->values[keys[i]].number = cJSON_IsTrue(value);
        else
            complete = false;
    }
    return complete;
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
#if(defined(PC_SIM) && PC_SIM) || defined(PGS_SETTING_TESTS_ONLY)
    data->values[KEY_BATTERY_LEVEL].number    = 78;
    data->values[KEY_BATTERY_CHARGING].number = CHARGE_ACTIVE;
    data->battery                             = (battery_readings_t){
                                    .level_reported = true, .millivolts = 4012, .temperature_reported = true, .deci_celsius = 286};
#else
    /* No meter provider on the board yet. Never present sample telemetry as live. */
    data->values[KEY_BATTERY_CHARGING].number = CHARGE_UNKNOWN;
#endif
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

static bool init_data(settings_data_t * data, const cJSON * profile)
{
    *data = defaults;
    load_battery(data);
#if defined(PC_SIM) && PC_SIM
    const char * clock_mode = getenv("PGS_SIM_CLOCK");
    if(!clock_mode || strcmp(clock_mode, "editor"))
        data->clock = (clock_info_t){.mode        = CLOCK_OBSERVED,
                                     .desktop     = LANGUAGE_ZH,
                                     .local_zone  = ZONE_SHANGHAI,
                                     .ntpd        = OBS_YES,
                                     .kernel_sync = OBS_NO,
                                     .rtc         = OBS_NO,
                                     .available   = {true, true, true},
                                     .offset      = {0, 28800, 32400}};
    if(clock_mode && !strcmp(clock_mode, "missing"))
        data->clock =
            (clock_info_t){.mode = CLOCK_OBSERVED, .local_zone = ZONE_UNKNOWN, .available = {true, false, false}};
    const char * mode = getenv("PGS_SIM_AUDIO");
    if(mode && (!strcmp(mode, "local") || !strcmp(mode, "mismatch"))) {
        data->audio        = (audio_inventory_t){.status = AUDIO_READY,
                                                 .count  = 3,
                                                 .items  = {{"rockchipes8311", 0, 0, false, .instance = 1},
                                                            {"rockchipes8311", 0, 0, true},
                                                            {"rk3506acodecmic", 1, 0, true}}};
        const char * model = getenv("PGS_ESCREEN_MODEL");
        if(model && !strcmp(model, "229"))
            data->audio =
                (audio_inventory_t){.status = AUDIO_READY, .count = 1, .items = {{"rk3506acodecmic", 0, 0, true}}};
    } else if(mode && !strcmp(mode, "empty"))
        data->audio.status = AUDIO_READY;
    else if(mode && !strcmp(mode, "error"))
        data->audio.status = AUDIO_UNREADABLE;
    if(mode && (!strcmp(mode, "mic") || !strcmp(mode, "mic-error") || !strcmp(mode, "mic-agc"))) {
        data->audio = (audio_inventory_t){
            .status = AUDIO_READY,
            .count  = 1,
            .items  = {{.card     = "USB_Mic",
                        .index    = 2,
                        .capture  = true,
                        .instance = 42,
                        .input = {.gain = true, .gate = true, .automatic = !strcmp(mode, "mic-agc"), .percent = 60}}}};
    }
    if(data->audio.status && data->audio.count == 1 && !strcmp(data->audio.items[0].card, "rk3506acodecmic")) {
        audio_pcm_t * pcm  = &data->audio.items[0];
        pcm->instance      = 1;
        pcm->input.gain    = true;
        pcm->input.percent = 50;
    }
    if(data->audio.status) {
        data->playback = data->audio.status == AUDIO_UNREADABLE ? PLAYBACK_FAILED
                         : data->audio.count != 3               ? PLAYBACK_WAIT
                         : !strcmp(mode, "mismatch")            ? PLAYBACK_DIFFERENT
                                                                : PLAYBACK_MATCH;
    }
#endif
    bool complete = apply_preferences(data, profile);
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
#if defined(PC_SIM) && PC_SIM
    mock_usb_init(data, getenv("PGS_SIM_USB"));
#endif
    return complete;
}

static void load(settings_data_t * data)
{
    const pgs_app_paths_t * paths = pgs_paths();
    char * text                   = NULL;
    if(setting_paths(paths)) {
        text = pgs_read_config(paths);
        if(!text) text = read_text_file(paths->defaults);
    }
    cJSON * profile = text ? cJSON_ParseWithOpts(text, NULL, true) : NULL;
    free(text);
    init_data(data, profile);
    cJSON_Delete(profile);
}

static system_result_t system_action(settings_data_t * data, setting_id_t action, int * job)
{
    if(action == KEY_SYSTEM_RESTART || action == KEY_SYSTEM_LOADER)
        return platform_reboot(action == KEY_SYSTEM_LOADER, job);
    const pgs_app_paths_t * paths = pgs_paths();
    if(action != KEY_SYSTEM_RESET || !setting_paths(paths)) return SYSTEM_FAILED;

    /* Replace only this app's private preferences, never its hardware policy,
     * installed packages or another app's data. Do not clear before writing. */
    char * text = read_text_file(paths->defaults);
    if(!text) return SYSTEM_FAILED;
    cJSON * root           = cJSON_ParseWithOpts(text, NULL, true);
    settings_data_t * next = malloc(sizeof(*next));
    bool ok                = next && init_data(next, root) && pgs_write_config(paths, text);
    cJSON_Delete(root);
    free(text);
    if(ok) {
        /* Apply exactly the validated snapshot. Keep the job until usb_test_reset
         * can cancel it and poll can reap it. Partitions aren't preferences. */
        next->usb_ping = data->usb_ping;
        memcpy(next->partitions, data->partitions, sizeof(next->partitions));
        *data = *next;
    }
    free(next);
    return ok ? SYSTEM_DONE : SYSTEM_FAILED;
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
    if((key == KEY_SOUND_VOLUME || key == KEY_SOUND_MUTE) && data->playback == PLAYBACK_DIFFERENT)
        data->playback = PLAYBACK_MATCH;
    if(data->values[key].number != value) feedback_saved(data, key, value);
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

static bool poll_mock(settings_data_t * data, uint32_t elapsed)
{
    bool changed = mock_poll_usb_ping(data, elapsed);
    if(mock_usb_tick(data, elapsed)) data->info_changed = changed = true;
    if(data->usb_watched && data->request_info) {
        data->request_info = data->usb_refresh = false;
        data->info_changed = changed = true;
    }
    input_command_t * cmd = &data->input_command;
    if(cmd->op) {
        const char * mode  = getenv("PGS_SIM_AUDIO");
        data->input_failed = true;
        for(int i = 0; i < data->audio.count; i++) {
            audio_pcm_t * pcm = &data->audio.items[i];
            if(!mic_same_input(pcm, &cmd->target) || (mode && !strcmp(mode, "mic-error"))) continue;
            if(cmd->op == INPUT_SET_GAIN && pcm->input.gain && !pcm->input.automatic)
                pcm->input.percent = cmd->value;
            else if(cmd->op == INPUT_SET_MUTE && pcm->input.gate)
                pcm->input.muted = cmd->value;
            else
                break;
            data->input_failed = false;
        }
        cmd->op             = INPUT_NO_WRITE;
        data->audio_changed = changed = true;
    }
    if(data->request_playback) {
        data->request_playback = false;
        if(data->playback == PLAYBACK_DIFFERENT) data->playback = PLAYBACK_MATCH;
        data->audio_changed = true;
        changed             = true;
    }
    return changed;
}

const settings_backend_t settings_default_backend = {
    .apps   = &platform_apps_backend,
    .clock  = &mock_clock_backend,
    .backup = &backup_provider,
    .ota    = &ota_provider,
    .proxy  = &mock_proxy_backend,
    .load   = load,
    .write  = write_value,
    .wifi   = &mock_wifi_backend,
#ifdef PGS_SETTING_TESTS_ONLY
    .bluetooth = &mock_bluetooth_backend,
#endif
    .usb_command      = mock_usb_command,
    .save_usb_network = save_usb_network,
    .ping_usb         = mock_ping_usb,
    .write_mic        = write_mic,
    .read_partitions  = platform_read_partitions,
    .read_keyboard    = platform_read_keyboard,
    .system_action    = system_action,
    .poll             = poll_mock,
};
