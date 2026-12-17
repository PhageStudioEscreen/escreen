#ifndef __PGS_TRANSITION_H__
#define __PGS_TRANSITION_H__

#include "lvgl/lvgl.h"

#define PGS_TRANSITION_MS 300

/*
 * Full-screen black fade transitions used when an application takes over or
 * releases the display.
 *
 * pgs_transition_fade_in():  screen goes from black to the app UI (startup).
 * pgs_transition_fade_out(): screen fades from the app UI to black (shutdown),
 *                            so the handover to the next owner never shows a
 *                            hard cut.
 *
 * Both are synchronous. Fade-in runs before the main loop, while fade-out
 * can also run inside an input callback without re-entering the timer loop.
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
