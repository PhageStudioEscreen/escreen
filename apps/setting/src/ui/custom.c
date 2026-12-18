#include "ui/view.h"

extern const settings_view_t wlan_view, bluetooth_view, usb_view;

const settings_view_t * const setting_views[PAGE_COUNT] = {
    [PAGE_WLAN] = &wlan_view,
    [PAGE_BT]   = &bluetooth_view,
    [PAGE_USB]  = &usb_view,
};
