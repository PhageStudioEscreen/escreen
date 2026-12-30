#pragma once

/* Returns only if automatic re-entry could not be started. */
void theme_restart(void);

#if !defined(PC_SIM) || !PC_SIM
int theme_relaunch_after_exit(void);
#endif
