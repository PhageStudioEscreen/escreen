#include "ui/view.h"

extern const settings_view_t wlan_view, bluetooth_view, usb_view, display_view, audio_view, microphone_view, apps_view;

const settings_view_t * const setting_views[PAGE_COUNT] = {
    [PAGE_APPS]       = &apps_view,
    [PAGE_WLAN]       = &wlan_view,
    [PAGE_BT]         = &bluetooth_view,
    [PAGE_USB]        = &usb_view,
    [PAGE_DISPLAY]    = &display_view,
    [PAGE_SOUND]      = &audio_view,
    [PAGE_MICROPHONE] = &microphone_view,
};
