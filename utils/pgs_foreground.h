#pragma once

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

/* One boot barrier per private session, not a heartbeat. Only the init-managed
 * desktop and app entry points publish it, after their first visible frame. */
static inline void pgs_foreground_ready(void)
{
#if !defined(PC_SIM) || !PC_SIM
    if(!getenv("PGS_SESSION_DIR") || !lv_display_get_default() || !pgs_get_lvgl_foreground()) return;
    int fd = open("/run/pgs-session/foreground-ready", O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0644);
    if(fd >= 0) close(fd);
#endif
}
