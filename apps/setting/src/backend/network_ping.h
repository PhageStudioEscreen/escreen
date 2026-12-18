#pragma once

/* Internet reachability is independent of USB configuration or association
 * with an access point. Each adapter owns its own result and pending job. */
typedef enum {
    NET_PING_IDLE,
    NET_PING_RUNNING,
    NET_PING_ONLINE,
    NET_PING_NO_REPLY,
    NET_PING_UNAVAILABLE
} network_ping_state_t;

typedef struct
{
    network_ping_state_t state;
    struct network_ping_job * job; /* Opaque to the UI. */
} network_ping_t;

enum { NETWORK_CHECK_MIN_MS = 1800, NETWORK_CHECK_TIMEOUT_MS = 7000, NETWORK_RESULT_MS = 1400 };
