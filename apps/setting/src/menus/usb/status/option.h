#pragma once

#include "settings_model.h"

/* Cable state is independent of the three configured gadget functions. */
static inline const char * usb_status(const settings_model_t * m)
{
    return settings_text(m, KEY_USB_STATUS);
}
