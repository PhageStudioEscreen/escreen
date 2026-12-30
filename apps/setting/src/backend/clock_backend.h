#pragma once

#include "pgs_clock.h"

/* These operations can block. Only the worker may call them. */
typedef struct
{
    const char * (*read)(pgs_clock_snapshot_t *);
    const char * (*save)(const pgs_clock_snapshot_t *, const char *, bool, pgs_clock_snapshot_t *);
} clock_backend_t;

typedef struct clock_job clock_job_t;
typedef struct
{
    char result[32];
    pgs_clock_snapshot_t snapshot;
} clock_reply_t;

extern const clock_backend_t mock_clock_backend;
clock_job_t * clock_job_start(const clock_backend_t * backend, const pgs_clock_snapshot_t * base,
                              const pgs_clock_snapshot_t * draft);
bool clock_job_poll(clock_job_t * job, clock_reply_t * reply);
void clock_job_release(clock_job_t * job);
