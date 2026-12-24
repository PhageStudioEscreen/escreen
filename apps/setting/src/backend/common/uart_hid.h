#pragma once

#include "backend/keyboard_backend.h"
#include <stddef.h>
#include "pgs_escreen_reports.h"

/* Vendor application collections and report numbers in the keyboard firmware. */
enum {
    VIA_IN      = ESCREEN_REPORT_ID_VIA_INPUT,
    VIA_OUT     = ESCREEN_REPORT_ID_VIA_OUTPUT,
    ESCREEN_IN  = ESCREEN_REPORT_ID_ESCREEN_INPUT,
    ESCREEN_OUT = ESCREEN_REPORT_ID_ESCREEN_OUTPUT
};
bool uart_hid_reports(keyboard_reports_t * reports, const uint8_t * data, size_t len);
bool uart_hid_same(const keyboard_info_t * a, const keyboard_info_t * b);
/* Validate the open file against the selected HID instance, not just its name. */
int uart_hid_open(const keyboard_info_t * info, bool writer);

/* sysfs is normally /sys; tests can supply a private device tree. */
void uart_hid_read(keyboard_info_t * info, const char * sysfs);
void platform_read_keyboard(keyboard_info_t * info);
