#pragma once
#include <stdbool.h>
#include <stdint.h>

/* A mixed port accepts both HTTP and SOCKS5. Use HTTP CONNECT on it. */
typedef enum { PGS_PROXY_HTTP, PGS_PROXY_SOCKS5, PGS_PROXY_MIXED } pgs_proxy_type_t;
typedef struct
{
    bool enabled;
    pgs_proxy_type_t type;
    char host[254]; /* ASCII domain or IPv4, never a URL */
    uint32_t port;
} pgs_proxy_config_t;

typedef struct
{
    char epoch[64];
    uint32_t revision;
    bool writable;
    pgs_proxy_config_t config;
} pgs_proxy_snapshot_t;

typedef struct
{
    /* "OK" or stable error code, see docs/setting-device/proxy.md. */
    char result[32];
    pgs_proxy_snapshot_t snapshot;    /* successful read/save only */
    uint32_t elapsed_ms, http_status; /* test only; HTTP status is from the origin */
} pgs_proxy_event_t;

typedef struct pgs_proxy_job pgs_proxy_job_t;

bool pgs_proxy_valid(const pgs_proxy_config_t * config);
/* Nonblocking, inputs copied. Keep one job per editor. Save against the
 * snapshot the user edited. Test does not save or alter running applications. */
pgs_proxy_job_t * pgs_proxy_read(void);
pgs_proxy_job_t * pgs_proxy_save(const pgs_proxy_snapshot_t * base, const pgs_proxy_config_t * draft);
pgs_proxy_job_t * pgs_proxy_test(const pgs_proxy_config_t * draft);
bool pgs_proxy_poll(pgs_proxy_job_t * job, pgs_proxy_event_t * event);
/* Release after polling or on exit. Cancels local waiting, not an accepted save. */
void pgs_proxy_free(pgs_proxy_job_t * job);
