#pragma once
#include "pgs_keyboard.h"
#include "pgs_escreen_reports.h"

/* Called only for the bound protocol-v1 session. Do not retain the
 * undefined tail of a state report or publish a key/WPM in telemetry. */
static inline void keyboard_decode(pgs_keyboard_indicators_t * v, pgs_keyboard_events_t * live, unsigned streams,
                                   const uint8_t * report, size_t size)
{
    if(escreen_monitor(report, size)) {
        if((streams & PGS_KBD_KEYS) && report[7] && live->count < sizeof(live->keys))
            live->keys[live->count++] = report[1];
        return;
    }
    if(!escreen_status(report, size)) return;
    const uint8_t * p = report + 2;
    switch(report[1]) {
        case id_scr_get_macro:
            v->known |= PGS_KBD_MACRO;
            v->macro = p[0] <= 5 ? p[0] : 0;
            v->slot1 = p[1] == 1;
            v->slot2 = p[2] == 1;
            break;
        case id_scr_get_layer:
            v->known |= PGS_KBD_LAYER;
            v->layer = p[0] < 8 ? p[0] : 0xff;
            break;
        case id_scr_get_led:
            v->known |= PGS_KBD_LOCKS;
            v->leds = p[0] & 3;
            break;
        case id_scr_get_output:
            v->known |= PGS_KBD_OUTPUT;
            v->mode   = p[0] <= 4 ? p[0] : 0;
            v->target = p[1] <= 6 && p[0] <= 4 ? p[1] : 0;
            for(unsigned i = 0; i < sizeof(v->outputs); ++i) v->outputs[i] = p[2 + i] <= 7 ? p[2 + i] : 0;
            break;
        case id_scr_get_wpm:
            if(streams & PGS_KBD_WPM) {
                live->has_wpm = true;
                live->wpm     = p[0];
            }
            break;
        default: break;
    }
}
