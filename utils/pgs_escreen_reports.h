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
