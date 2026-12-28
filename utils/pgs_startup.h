#pragma once

#include "lvgl/lvgl.h"

/* One launch, one display. The outgoing app must finish its fade to black
 * before handover. Only the new foreground owner draws the launch screen. */
void pgs_startup_begin(const char * app);

/* Optional, before constructing widgets: run bounded data/IO work off the
 * UI thread. The callback must not call LVGL. Returns after the work joins. */
void pgs_startup_prepare(void (*work)(void *), void * context);

/* Yield between steps of a large UI build, without dispatching app timers
 * or keys to half-built widgets. Call only on the LVGL thread. */
void pgs_startup_step(void);

/* Signal that the first page is built. Reveal it using the existing fade-in
 * budget; there is no minimum wait and no fabricated percentage. */
void pgs_startup_ready(lv_group_t * group, uint32_t fade_ms);
