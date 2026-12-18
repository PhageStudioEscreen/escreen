#pragma once

#include "core/page.h"

/* Dialog targets must not overlap any of the underlying form's item IDs. */
enum { IP_KEEP_EDITING = 0x100, IP_DISCARD };

static inline bool ip_confirm_select(int * selected, int id)
{
    if(id != IP_KEEP_EDITING && id != IP_DISCARD) return false;
    *selected = id;
    return true;
}

static inline bool ip_confirm_discard(int * selected, settings_key_t key)
{
    bool discard = key == NAV_ENTER && *selected == IP_DISCARD;
    if(key == NAV_BACK || key == NAV_ENTER)
        *selected = 0;
    else if(key != NAV_SCAN)
        *selected = *selected == IP_KEEP_EDITING ? IP_DISCARD : IP_KEEP_EDITING;
    return discard;
}
