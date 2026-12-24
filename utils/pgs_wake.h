#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

/* Shared only by settingsd and foreground applications. One descriptor per
 * process: POSIX record locks are released on close and on process death. */
int pgs_wake_open(void);
bool pgs_wake_foreground(int fd, bool active);
pid_t pgs_wake_owner(int fd);
bool pgs_wake_begin(int fd);
bool pgs_wake_end(int fd, uint64_t through_us);
bool pgs_wake_blocked(int fd, uint64_t event_us);
