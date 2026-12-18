#include "backend/mock/network_ping.h"

extern const bt_backend_t mock_bluetooth_backend;
extern const wifi_backend_t mock_wifi_backend;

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
                                             [KEY_DISPLAY_DIM]           = {.number = 1},
                                             [KEY_DISPLAY_TIMEOUT]       = {.number = 1},
                                             [KEY_DISPLAY_WAKE]          = {.number = 0},
                                             [KEY_SOUND_VOLUME]          = {.number = 45},
                                             [KEY_SOUND_MUTE]            = {.number = 0},
                                             [KEY_SOUND_KEYS]            = {.number = 0},
                                             [KEY_SOUND_SYSTEM]          = {.number = 1},
                                             [KEY_APPS_STARTUP]          = {.number = 0},
                                             [KEY_APPS_ORDER]            = {.number = 0},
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
                                             [KEY_VISIBILITY_HELLOWORLD] = {.number = 1},
                                             [KEY_VISIBILITY_KEYBOARD]   = {.text = "已显示"},
                                             [KEY_VISIBILITY_SETTINGS]   = {.text = "始终显示"},
                                             [KEY_VISIBILITY_MENU]       = {.text = "已显示"},
                                             [KEY_APP_INFO_NAME]         = {.number = 0},
                                             [KEY_APP_INFO_VERSION]      = {.text = "1.0.0"},
                                             [KEY_APP_INFO_SOURCE]       = {.text = "系统内置"},
                                             [KEY_APP_INFO_AUTHOR]       = {.text = "egahp"},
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

static void load(settings_data_t * data)
{
    *data = defaults;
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
    data->values[key].number = value;
    return true;
}

static bool save_usb_network(settings_data_t * data, const usb_network_t * config)
{
    data->usb_network = *config;
    return true;
}

const settings_backend_t settings_default_backend = {
    .load             = load,
    .write            = write_value,
    .wifi             = &mock_wifi_backend,
    .bluetooth        = &mock_bluetooth_backend,
    .save_usb_network = save_usb_network,
    .ping_usb         = mock_ping_usb,
    .poll             = mock_poll_usb_ping,
};
