#pragma once

#include "backend/ipv4_config.h"
#include "backend/network_ping.h"

#include <stdbool.h>
#include <stdint.h>

/* Interactive network IDs are stable slots, not row numbers. Read-only
 * snapshots may reorder slots and carry explicit identity tokens instead.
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

typedef enum {
    WIFI_IDLE,
    WIFI_SCANNING,
    WIFI_JOINING,
    WIFI_LEAVING,
    WIFI_DISABLING,
    WIFI_FORGETTING,
    WIFI_ENABLING,
    WIFI_SET_AUTO,
    WIFI_SET_IP,
    WIFI_TEST,
    WIFI_SET_PARAM
} wifi_operation_t;
typedef enum { STEP_DISCONNECT, STEP_ASSOCIATE, STEP_AUTH, STEP_IP, STEP_CHECK, WIFI_STEP_COUNT } wifi_step_t;
typedef struct
{
    wifi_operation_t op;
    int id;
    wifi_step_t steps[WIFI_STEP_COUNT];
    unsigned step, count; /* step == count: briefly show the completed result */
    uint32_t elapsed_ms, duration_ms;
} wifi_flow_t;

/* The legacy mock is interactive. Observed hardware stays read-only until
 * a compatible manager advertises control for this specific binding. */
typedef enum {
    WLAN_INTERACTIVE,
    WLAN_PROBING,
    WLAN_ABSENT,
    WLAN_MULTIPLE,
    WLAN_BLOCKED,
    WLAN_NO_CONTROL,
    WLAN_UNAVAILABLE,
    WLAN_DISABLED,
    WLAN_READY
} wlan_status_t;

/* Zero means the driver did not report a supported value. */
typedef enum { WIFI_TX_RATE, WIFI_LPS, WIFI_PARAMS } wifi_param_t;
enum { WIFI_RATE_AUTO = 1, WIFI_RATE_24, WIFI_RATE_36, WIFI_RATE_54 };
enum { WIFI_LPS_OFF = 1, WIFI_LPS_MIN, WIFI_LPS_MAX };

static inline int wifi_param_count(wifi_param_t param)
{
    return param == WIFI_TX_RATE ? WIFI_RATE_54 : param == WIFI_LPS ? WIFI_LPS_MAX : 0;
}

/* Driver target for the sampled TX rate, not received signal strength.
 * 0 dBm is valid, so absence needs its own flag. */
typedef struct
{
    bool valid;
    int mbm; /* hundredths of a dBm */
} wifi_tx_power_t;

typedef enum { RADIO_UNKNOWN, RADIO_CLEAR, RADIO_SOFT_BLOCK, RADIO_HARD_BLOCK } wlan_radio_t;
typedef enum { SCAN_NONE, SCAN_COMPLETE, SCAN_REFUSED, SCAN_TIMEOUT, SCAN_FAILED } wlan_scan_t;

typedef struct
{
    wlan_status_t status;
    wlan_radio_t radio;
    int param[WIFI_PARAMS];
    wifi_tx_power_t tx_power;
    uint64_t binding;
    wlan_scan_t scan;
    char interface[16], address[16];
    bool up, truncated, managed;
    bool unsupported[WIFI_CAPACITY], reauthenticate[WIFI_CAPACITY];
    /* Nonzero tokens survive reordering, not replacement or rebinding. */
    uint64_t token[WIFI_CAPACITY];
} wlan_observation_t;

typedef struct
{
    wlan_observation_t observation;
    uint64_t scan_focus;  /* Keep this observation if the scan exceeds capacity. */
    const char * failure; /* Localized, never a controller reply or a credential. */
    void * context;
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

static inline bool wifi_read_only(const wifi_snapshot_t * w)
{
    return w->observation.status != WLAN_INTERACTIVE && !w->observation.managed;
}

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
    void (*close)(wifi_snapshot_t *);
    void (*test)(wifi_snapshot_t *, int id);
    void (*set_param)(wifi_snapshot_t *, wifi_param_t param, int value);
} wifi_backend_t;
