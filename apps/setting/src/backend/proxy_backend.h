#pragma once
#include "pgs_proxy.h"

/* Each request owns a copy of its arguments. Only the UI thread consumes
 * results. A watch is passive, optional and lives only as long as a test. */
typedef struct
{
    pgs_proxy_job_t * (*read)(void);
    pgs_proxy_job_t * (*save)(const pgs_proxy_snapshot_t *, const pgs_proxy_config_t *);
    pgs_proxy_job_t * (*test)(const pgs_proxy_config_t *);
    bool (*poll)(pgs_proxy_job_t *, pgs_proxy_event_t *, uint32_t);
    void (*release)(pgs_proxy_job_t *);
    /* Nonnegative tokens (including fd 0) transfer to the caller; negative means unavailable. */
    int (*watch)(void);
    bool (*changed)(int);
    void (*unwatch)(int);
} proxy_backend_t;

extern const proxy_backend_t device_proxy_backend, mock_proxy_backend;
