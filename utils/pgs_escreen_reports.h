#pragma once

/* UART-HID report IDs shared by the keyboard UI and display service. */
enum escreen_report_ids {
    /* Reserved */
    ESCREEN_REPORT_ID_RESERVED,

    /* Keyboard input report. */
    ESCREEN_REPORT_ID_KEYBOARD,
    /* Mouse input report. */
    ESCREEN_REPORT_ID_MOUSE,
    /* System control input report. */
    ESCREEN_REPORT_ID_SYSTEM_CTRL,
    /* Consumer control input report. */
    ESCREEN_REPORT_ID_CONSUMER_CTRL,
    /* Programmable button input report. */
    ESCREEN_REPORT_ID_PROGRAMMABLE_BUTTON,
    /* Keyboard NKRO input report. */
    ESCREEN_REPORT_ID_NKRO,
    /* Joystick input report. */
    ESCREEN_REPORT_ID_JOYSTICK,
    /* Digitizer input report. */
    ESCREEN_REPORT_ID_DIGITIZER,
    /* Dial input report. */
    ESCREEN_REPORT_ID_DIAL,
    /* Keyboard output report. */
    ESCREEN_REPORT_ID_KEYBOARD_LEDS,

    /* via input report */
    ESCREEN_REPORT_ID_VIA_INPUT,
    /* via input output */
    ESCREEN_REPORT_ID_VIA_OUTPUT,

    /* escreen input report */
    ESCREEN_REPORT_ID_ESCREEN_INPUT,
    /* escreen output report */
    ESCREEN_REPORT_ID_ESCREEN_OUTPUT,

    /* escreen monitor report */
    ESCREEN_REPORT_ID_MONITOR_INPUT = 0x0f,
};

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* These are query IDs, not HID report IDs. No generic output command. */
enum escreen_command_id {
    id_scr_get_protocol_version = 0x01,
    id_scr_get_macro            = 0x20,
    id_scr_get_layer,
    id_scr_get_led,
    id_scr_get_output,
    id_scr_get_bat,
    id_scr_get_wpm,
    id_scr_get_sleep
};

enum { ESCREEN_STATE_SIZE = 22, ESCREEN_READ_SIZE = 64 };

static inline bool escreen_status(const uint8_t * data, size_t size)
{
    return size == ESCREEN_STATE_SIZE && data[0] == ESCREEN_REPORT_ID_ESCREEN_INPUT &&
           (data[1] == id_scr_get_protocol_version || (data[1] >= id_scr_get_macro && data[1] <= id_scr_get_sleep));
}

static inline bool escreen_monitor(const uint8_t * data, size_t size)
{
    return (size == 8 || size == 9) && data[0] == ESCREEN_REPORT_ID_MONITOR_INPUT && data[7] <= 1;
}
