#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { MAX_INPUTS = 12 };
typedef struct
{
    int fd;
    bool held, dropped, navigation, keyboard;
} activity_source_t;

typedef struct
{
    activity_source_t devices[MAX_INPUTS];
    unsigned count;
    int changes, gate, foreground, monitor;
    int64_t monitor_retry;
    bool safe, reliable, held, shielded, waking;
    int64_t last, next_scan, release_by;
} activity_t;

/* Paths are relative to the daemon's fixed root, or the test fixture. */
bool activity_uart_source(const char * phys, unsigned major_no, unsigned minor_no);
void activity_finish_wake(activity_t * a, int64_t now);
void activity_init(activity_t * a);
void activity_close(activity_t * a);
void activity_update(activity_t * a, int64_t now);
bool activity_shield(activity_t * a, int64_t now);
void activity_release(activity_t * a);
int64_t display_time(void);
