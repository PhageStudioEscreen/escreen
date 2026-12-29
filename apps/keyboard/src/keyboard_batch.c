#include "keyboard_hidraw.h"
#include <string.h>

/* Only the defined payload prefix is meaningful. There is deliberately
 * no battery, sleep, version or VIA entry in this passive state map. */
static const struct
{
    uint8_t indicator, size;
} fields[] = {
    [id_scr_get_macro - id_scr_get_macro]  = {KEYBOARD_MACRO, 3},
    [id_scr_get_layer - id_scr_get_macro]  = {KEYBOARD_LAYER, 1},
    [id_scr_get_led - id_scr_get_macro]    = {KEYBOARD_LOCKS, 1},
    [id_scr_get_output - id_scr_get_macro] = {KEYBOARD_OUTPUT, 8},
    [id_scr_get_wpm - id_scr_get_macro]    = {KEYBOARD_WPM, 1},
};

unsigned keyboard_indicator(uint8_t command)
{
    if(command < id_scr_get_macro || command > id_scr_get_wpm) return 0;
    return fields[command - id_scr_get_macro].indicator;
}

void keyboard_batch_receive(keyboard_batch_t * batch, const uint8_t * report, size_t size)
{
    if(escreen_monitor(report, size)) {
        if(report[7] && batch->count < sizeof(batch->keys)) batch->keys[batch->count++] = report[1];
        return;
    }
    if(!escreen_status(report, size) || !keyboard_indicator(report[1])) return;
    unsigned i = report[1] - id_scr_get_macro;
    memcpy(batch->fields[i], report + 2, fields[i].size);
    batch->updated |= fields[i].indicator;
}

void keyboard_batch_export(const keyboard_batch_t * batch, keyboard_frame_t * frame)
{
    const uint8_t * macro  = batch->fields[0];
    const uint8_t * output = batch->fields[id_scr_get_output - id_scr_get_macro];
    uint8_t leds           = batch->fields[id_scr_get_led - id_scr_get_macro][0];

    *frame = (keyboard_frame_t){
        .reset     = batch->reset,
        .updated   = batch->updated,
        .macro     = macro[0],
        .slot1     = macro[1] == 1,
        .slot2     = macro[2] == 1,
        .layer     = batch->fields[id_scr_get_layer - id_scr_get_macro][0],
        .caps_lock = (leds & 2) != 0,
        .num_lock  = (leds & 1) != 0,
        .mode      = output[0],
        .target    = output[1],
        .charge    = batch->charge,
        .level     = batch->level,
        .wpm       = batch->fields[id_scr_get_wpm - id_scr_get_macro][0],
        .count     = batch->count,
    };
    memcpy(frame->outputs, output + 2, sizeof(frame->outputs));
    memcpy(frame->keys, batch->keys, frame->count);
}
