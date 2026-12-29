#pragma once

/* Controlled shutdown; the supervisor must try the rescue level, not respawn. */
enum { GUARD_RESTORE_FAILED = 3 };

/* Called before GLib starts threads. Return -1 in the worker, exit status
 * in the supervisor. Both inherit the same exclusive open-file lock. */
int guard_start(int * heartbeat);
