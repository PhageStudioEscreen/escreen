#include "keyboard_hidraw.h"
#include <string.h>

static uint8_t charge(const pgs_keyboard_t * k)
{
    return k->has_level && !strcmp(k->sample, "Fresh") ? k->charge : PGS_CHARGE_UNKNOWN;
}

/* Apply only changed groups: a new battery reading must not restart a
 * blinking output icon. Missing status is distinct from a measured zero. */
void keyboard_project(keyboard_frame_t * f, keyboard_needs_t needs, const pgs_keyboard_t * previous,
                      const pgs_keyboard_t * current)
{
    const pgs_keyboard_indicators_t * a = &previous->indicators;
    const pgs_keyboard_indicators_t * b = &current->indicators;
    uint8_t power                       = charge(current);
    if(needs.battery && (charge(previous) != power || (power && previous->level != current->level))) {
        f->updated |= KEYBOARD_BATTERY;
        f->charge = power;
        f->level  = f->charge ? current->level : 0;
    }
    if(!current->has_indicators) return;
    unsigned added = b->known & ~a->known;
    if((needs.indicators & KEYBOARD_MACRO) && (b->known & PGS_KBD_MACRO) &&
       ((added & PGS_KBD_MACRO) || a->macro != b->macro || a->slot1 != b->slot1 || a->slot2 != b->slot2)) {
        f->updated |= KEYBOARD_MACRO;
        f->macro = b->macro;
        f->slot1 = b->slot1;
        f->slot2 = b->slot2;
    }
    if((needs.indicators & KEYBOARD_LAYER) && (b->known & PGS_KBD_LAYER) &&
       ((added & PGS_KBD_LAYER) || a->layer != b->layer)) {
        f->updated |= KEYBOARD_LAYER;
        f->layer = b->layer;
    }
    if((needs.indicators & KEYBOARD_LOCKS) && (b->known & PGS_KBD_LOCKS) &&
       ((added & PGS_KBD_LOCKS) || a->leds != b->leds)) {
        f->updated |= KEYBOARD_LOCKS;
        f->caps_lock = (b->leds & 2) != 0;
        f->num_lock  = (b->leds & 1) != 0;
    }
    if((needs.indicators & KEYBOARD_OUTPUT) && (b->known & PGS_KBD_OUTPUT) &&
       ((added & PGS_KBD_OUTPUT) || a->mode != b->mode || a->target != b->target ||
        memcmp(a->outputs, b->outputs, sizeof(b->outputs)))) {
        f->updated |= KEYBOARD_OUTPUT;
        f->mode   = b->mode;
        f->target = b->target;
        memcpy(f->outputs, b->outputs, sizeof(f->outputs));
    }
}
