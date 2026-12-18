#pragma once

#include "backend/ipv4_config.h"
#include "backend/network_ping.h"

#include <stdbool.h>
#include <stdint.h>

/* Network IDs are stable slots within one provider instance, not row numbers.
 * A provider owns the strings and publishes snapshots on the main thread. */
enum { WIFI_CAPACITY = 32 };
typedef struct
{
    const char * ssid;
    int dbm;
    unsigned channel;
    bool secure;
    const char * ip;
    const char * router;
    unsigned mbps;
    const char * standard;
    const char *band, *security;
    const char *mask, *dns;
} settings_network_t;

typedef struct
{
    bool manual;
    ipv4_values_t value;
} wifi_ip_config_t;

static inline bool wifi_ip_equal(const wifi_ip_config_t * a, const wifi_ip_config_t * b)
{
    /* In DHCP mode the editor may prefill a local copy of the lease. */
    return a->manual == b->manual && (!a->manual || ipv4_values_equal(a->value, b->value));
}

typedef enum { WIFI_IDLE, WIFI_SCANNING, WIFI_JOINING, WIFI_LEAVING, WIFI_DISABLING, WIFI_FORGETTING } wifi_operation_t;
typedef enum { STEP_DISCONNECT, STEP_ASSOCIATE, STEP_AUTH, STEP_IP, STEP_CHECK, WIFI_STEP_COUNT } wifi_step_t;
typedef struct
{
    wifi_operation_t op;
    int id;
    wifi_step_t steps[WIFI_STEP_COUNT];
    unsigned step, count; /* step == count: briefly show the completed result */
    uint32_t elapsed_ms, duration_ms;
} wifi_flow_t;

typedef struct
{
    const settings_network_t * networks;
    int network_count;
    int visible[WIFI_CAPACITY], visible_count;
    unsigned scan_generation;
    bool enabled, simulated;
    int connected, last; /* -1 when absent */
    bool saved[WIFI_CAPACITY], auto_join[WIFI_CAPACITY];
    wifi_ip_config_t ip[WIFI_CAPACITY];
    wifi_flow_t flow;
    network_ping_t ping; /* Only for the currently associated network. */
    bool poll_pending;   /* Finish asynchronous cleanup even after leaving the page. */
} wifi_snapshot_t;

typedef enum { WIFI_NO_CHANGE, WIFI_PROGRESS, WIFI_SNAPSHOT } wifi_update_t;

/* Commands never block or call LVGL. Password and config pointers are
 * borrowed for this call only. poll() publishes one coherent result. */
typedef struct
{
    void (*init)(wifi_snapshot_t *);
    void (*scan)(wifi_snapshot_t *);
    void (*power)(wifi_snapshot_t *, bool enabled);
    void (*join)(wifi_snapshot_t *, int id, const char * password);
    void (*leave)(wifi_snapshot_t *, int id);
    void (*forget)(wifi_snapshot_t *, int id);
    void (*set_auto_join)(wifi_snapshot_t *, int id, bool enabled);
    void (*save_ip)(wifi_snapshot_t *, int id, const wifi_ip_config_t * config);
    void (*cancel)(wifi_snapshot_t *);
    wifi_update_t (*poll)(wifi_snapshot_t *, uint32_t elapsed_ms);
} wifi_backend_t;
