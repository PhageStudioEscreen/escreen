#ifndef __PGS_TRANSITION_H__
#define __PGS_TRANSITION_H__

#include "lvgl/lvgl.h"

/*
 * Full-screen black fade transitions used when an application takes over or
 * releases the display.
 *
 * pgs_transition_fade_in():  screen goes from black to the app UI (startup).
 * pgs_transition_fade_out(): screen fades from the app UI to black (shutdown),
 *                            so the handover to the next owner never shows a
 *                            hard cut.
 *
 * Both are synchronous: they drive lv_timer_handler() internally until the
 * animation completes, so callers can invoke them right before/after building
 * their UI without restructuring their main loop. The overlay is created on
 * the active screen and removed once the fade-in finishes; for fade-out the
 * overlay stays at full black until the process exits.
 */

/* Fade the screen from black to the current content over `duration_ms`.
 * Call once, right after the display is initialized and the first UI frames
 * are built, before entering the main loop. Blocks until done. */
void pgs_transition_fade_in(uint32_t duration_ms);

/* Fade the screen from the current content to black over `duration_ms`.
 * Call right before releasing the display / exiting, so the next owner
 * takes over a black screen instead of a hard cut. Blocks until done and
 * leaves the overlay covering the screen in full black. */
void pgs_transition_fade_out(uint32_t duration_ms);

#endif /* __PGS_TRANSITION_H__ */