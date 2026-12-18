#include "settings_model.h"
#include "status/option.h"
#include "tethering/option.h"
#include "mtp/option.h"
#include "adb/option.h"

static const char * summary(const settings_model_t * m, char scratch[SETTINGS_SUMMARY_SIZE])
{
    (void)scratch;
    return settings_number(m, KEY_USB_TETHERING) ? "USB 网络" : settings_text(m, KEY_USB_STATUS);
}

const settings_page_def_t usb_page = {
    .title   = "USB",
    .icon    = "usb",
    .summary = summary,
    .items   = {&status_option, &tethering_option, &mtp_option, &adb_option},
};
