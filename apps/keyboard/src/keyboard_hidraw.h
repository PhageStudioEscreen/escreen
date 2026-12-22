#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include "pgs_modules.h"
#include "pgs_escreen_reports.h"

extern pthread_mutex_t hidraw_mutex;
extern chry_ringbuffer_t hidraw_rxrb;

enum escreen_command_id {
    id_scr_get_protocol_version = 0x01,

    id_scr_get_macro  = 0x20,
    id_scr_get_layer  = 0x21,
    id_scr_get_led    = 0x22,
    id_scr_get_output = 0x23,
    id_scr_get_bat    = 0x24,
    id_scr_get_wpm    = 0x25,
    id_scr_get_sleep  = 0x26,

    id_scr_set_record = 0x80,

};

typedef union
{
    uint8_t raw;
    struct
    {
        bool num_lock : 1;
        bool caps_lock : 1;
        bool scroll_lock : 1;
        bool compose : 1;
        bool kana : 1;
        uint8_t reserved : 3;
    };
} keyboard_led_t;

void keyboard_hidraw_init(void);
