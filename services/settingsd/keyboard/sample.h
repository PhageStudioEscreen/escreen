#pragma once
#include "pgs_keyboard.h"

/* Decode fields independently. ERROR + 100 is the Nordic boot placeholder,
 * indistinguishable from a real value until this binding reports a level. */
static inline bool keyboard_sample(pgs_keyboard_t * state, bool * observed, uint8_t charge, uint8_t level)
{
    state->has_level = level <= 100 && (*observed || charge != 0 || level != 100);
    state->level     = state->has_level ? level : 0;
    state->charge    = charge == 1 ? PGS_CHARGE_IDLE : charge == 2 ? PGS_CHARGE_ACTIVE : PGS_CHARGE_UNKNOWN;
    *observed |= state->has_level;
    return state->has_level || state->charge != PGS_CHARGE_UNKNOWN;
}
