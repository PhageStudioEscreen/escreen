#include "keyboard_hidraw.h"
#include <string.h>

void keyboard_batch_receive(keyboard_batch_t * batch, const uint8_t * report, size_t size)
{
    if(escreen_monitor(report, size)) {
        if(report[7] && batch->count < sizeof(batch->keys)) batch->keys[batch->count++] = report[1];
        return;
    }
    if(!escreen_status(report, size)) return;
    size_t n;
    switch(report[1]) {
        case id_scr_get_macro: n = 3; break;
        case id_scr_get_layer:
        case id_scr_get_led:
        case id_scr_get_wpm: n = 1; break;
        case id_scr_get_output: n = 8; break;
        /* No 0x24 here: the validated service snapshot owns the battery.
         * 0x26 is not a display control. */
        default: return;
    }
    unsigned i = report[1] - id_scr_get_macro;
    memcpy(batch->fields[i], report + 2, n);
    batch->updated |= 1u << i;
}
