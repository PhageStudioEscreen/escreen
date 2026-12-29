#pragma once

#include "backend/keyboard_backend.h"
#include <stddef.h>

/* Vendor application collections and report numbers in the keyboard firmware. */
enum { VIA_IN = 11, VIA_OUT = 12, ESCREEN_IN = 13, ESCREEN_OUT = 14, ESCREEN_GET_VERSION = 1 };
bool uart_hid_reports(keyboard_reports_t * reports, const uint8_t * data, size_t len);
void uart_hid_probe_version(keyboard_info_t * info);

/* sysfs is normally /sys; tests can supply a private device tree. */
void uart_hid_read(keyboard_info_t * info, const char * sysfs);
void platform_read_keyboard(keyboard_info_t * info);
