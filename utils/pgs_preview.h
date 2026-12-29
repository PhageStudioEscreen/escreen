#pragma once

/* Attach to the current full-frame display, once. LV_EVENT_DELETE releases
 * the listener on handover. SDL simulators have their own noVNC transport. */
#if defined(PC_SIM) && PC_SIM && !defined(PGS_PREVIEW_TEST)
static inline void pgs_preview_open(void) {}
#else
void pgs_preview_open(void);
#endif
