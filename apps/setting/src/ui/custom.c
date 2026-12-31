#include "ui/view.h"

extern const settings_view_t wlan_view, bluetooth_view, usb_view, display_view, audio_view, microphone_view, apps_view;
extern const settings_view_t backup_view, proxy_view, battery_view, more_view, keyboard_view, keyboard_details_view;

const settings_view_t * const setting_views[PAGE_COUNT] = {
    [PAGE_APPS]             = &apps_view,
    [PAGE_WLAN]             = &wlan_view,
    [PAGE_BT]               = &bluetooth_view,
    [PAGE_USB]              = &usb_view,
    [PAGE_KEYBOARD]         = &keyboard_view,
    [PAGE_DISPLAY]          = &display_view,
    [PAGE_SOUND]            = &audio_view,
    [PAGE_MICROPHONE]       = &microphone_view,
    [PAGE_BATTERY]          = &battery_view,
    [PAGE_PROXY]            = &proxy_view,
    [PAGE_BACKUP]           = &backup_view,
    [PAGE_MORE]             = &more_view,
    [PAGE_ABOUT]            = &more_view,
    [PAGE_LANGUAGE]         = &more_view,
    [PAGE_STORAGE]          = &more_view,
    [PAGE_SYSTEM]           = &more_view,
    [PAGE_KEYBOARD_DETAILS] = &keyboard_details_view,
};
